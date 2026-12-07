"""Integration tests against the real C++ HTTP server and JSONL storage."""
import concurrent.futures
import http.client
import json
from pathlib import Path
import resource
import socket
import subprocess
import sys
import tempfile
import time
import unittest

SERVER = Path(sys.argv.pop(1)).resolve()
TIMESTAMP = "2026-12-07T12:00:00Z"


class HttpIntegrationTests(unittest.TestCase):
    def setUp(self):
        # Each test has its own configuration, port and journal.
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name)
        self.journal = self.directory / "measurements.jsonl"
        self.process = None
        self.addCleanup(self.stop_server)

    def start_server(self, fail_writes=False):
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            self.port = sock.getsockname()[1]
        config = {
            "host": "127.0.0.1", "port": self.port, "threads": 4,
            "max_body_bytes": 65536, "timeout_seconds": 5,
            "window_size": 3, "threshold": 2.5,
            "journal_path": str(self.journal), "sensor_ids": ["A", "B"],
        }
        config_path = self.directory / "config.json"
        config_path.write_text(json.dumps(config), encoding="utf-8")

        def limit_file_size():
            # Inject an actual OS write failure, without changing production code.
            resource.setrlimit(resource.RLIMIT_FSIZE, (0, 0))

        self.process = subprocess.Popen(
            [str(SERVER), str(config_path)], cwd=self.directory,
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
            preexec_fn=limit_file_size if fail_writes else None,
            restore_signals=not fail_writes,
        )
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            if self.process.poll() is not None:
                self.fail(f"Server exited early: {self.process.returncode}")
            try:
                status, _, _ = self.request("GET", "/metrics")
                if status == 200:
                    return
            except OSError:
                time.sleep(0.02)
        self.fail("Server did not become ready")

    def stop_server(self):
        if self.process is not None:
            if self.process.poll() is None:
                self.process.terminate()
                try:
                    self.process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    self.process.kill()
                    self.process.wait(timeout=5)
            self.process = None

    def request(self, method, path, body=None, content_type="application/json"):
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=5)
        try:
            conn.request(method, path, body=body, headers={"Content-Type": content_type})
            response = conn.getresponse()
            return response.status, response.getheader("Content-Type"), response.read().decode()
        finally:
            conn.close()

    def post(self, value, sensor="A", timestamp=TIMESTAMP):
        body = json.dumps({"sensor_id": sensor, "timestamp": timestamp, "value": value})
        status, content_type, response = self.request("POST", "/measurements", body)
        self.assertEqual(content_type, "application/json")
        return status, json.loads(response)

    def accepted(self, value, sensor="A"):
        status, result = self.post(value, sensor)
        self.assertEqual(status, 200)
        return result

    def seed(self):
        for value in (1, 2, 3):
            self.assertEqual(self.accepted(value)["status"], "warming_up")

    def records(self):
        return [json.loads(line) for line in self.journal.read_text().splitlines()]

    def test_normal_response(self):
        self.start_server()
        self.seed()
        result = self.accepted(2)
        self.assertEqual(result, {
            "measurement_id": "m-4", "sensor_id": "A", "timestamp": TIMESTAMP,
            "value": 2, "status": "normal", "threshold": 2.5, "deviation": 0,
            "deviation_status": "available", "alert_id": None, "delivery_status": None,
        })

    def test_anomaly_and_append(self):
        self.start_server()
        self.seed()
        result = self.accepted(5)
        self.assertEqual(result["status"], "anomaly")
        self.assertEqual(result["alert_id"], "a-4")
        self.assertEqual(result["delivery_status"], "pending")
        self.assertAlmostEqual(result["deviation"], 3.6742346141747673)
        records = self.records()
        self.assertEqual([r["value"] for r in records], [1, 2, 3, 5])
        self.assertEqual(records[-1], result)

    def test_sensor_isolation(self):
        self.start_server()
        self.seed()
        result = self.accepted(100, "B")
        self.assertEqual(result["status"], "warming_up")
        self.assertEqual(self.accepted(5)["status"], "anomaly")

    def test_invalid_requests_do_not_change_state(self):
        self.start_server()
        self.seed()
        invalid = ["{", "{}", json.dumps({"sensor_id": "A", "timestamp": TIMESTAMP, "value": "5"}),
                   json.dumps({"sensor_id": "unknown", "timestamp": TIMESTAMP, "value": 5}),
                   json.dumps({"sensor_id": "A", "timestamp": "bad", "value": 5}),
                   '{"sensor_id":"A","timestamp":"' + TIMESTAMP + '","value":1e999}']
        for body in invalid:
            with self.subTest(body=body):
                code, content_type, response = self.request("POST", "/measurements", body)
                self.assertEqual(code, 400)
                self.assertEqual(content_type, "application/json")
                self.assertEqual(json.loads(response)["code"], "INVALID_MEASUREMENT")
        self.assertEqual(len(self.records()), 3)
        result = self.accepted(5)
        self.assertEqual(result["measurement_id"], "m-4")
        self.assertEqual(result["status"], "anomaly")

    def test_zero_variance(self):
        self.start_server()
        for _ in range(3):
            self.accepted(2)
        result = self.accepted(2)
        self.assertEqual(result["status"], "normal")
        self.assertIsNone(result["deviation"])
        result = self.accepted(3)
        self.assertEqual(result["status"], "anomaly")
        self.assertEqual(result["deviation_status"], "zero_variance")
        self.assertIsNone(result["deviation"])

    def test_restart_restores_history_and_ids(self):
        self.start_server()
        self.seed()
        self.stop_server()
        self.start_server()
        result = self.accepted(5)
        self.assertEqual(result["measurement_id"], "m-4")
        self.assertEqual(result["status"], "anomaly")
        self.assertEqual(len(self.records()), 4)

    def test_parallel_requests_are_persisted_once_each(self):
        self.start_server()
        with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
            responses = list(pool.map(self.post, range(40)))
        self.assertTrue(all(code == 200 for code, _ in responses))
        expected = {f"m-{i}" for i in range(1, 41)}
        self.assertEqual({r["measurement_id"] for _, r in responses}, expected)
        records = self.records()
        self.assertEqual(len(records), 40)
        self.assertEqual({r["measurement_id"] for r in records}, expected)
        self.assertEqual({r["value"] for r in records}, set(range(40)))

    def test_metrics(self):
        self.start_server()
        self.seed()
        self.accepted(5)
        status, _, body = self.request("GET", "/metrics")
        self.assertEqual(status, 200)
        self.assertEqual(body, "measurements_processed_total 4\nanomalies_detected_total 1\n")

    def test_write_error_returns_500(self):
        self.start_server(fail_writes=True)
        code, result = self.post(1)
        self.assertEqual(code, 500)
        self.assertEqual(result["code"], "INTERNAL_ERROR")
        self.assertEqual(self.journal.stat().st_size, 0)
        status, _, body = self.request("GET", "/metrics")
        self.assertEqual(status, 200)
        self.assertEqual(body, "measurements_processed_total 0\nanomalies_detected_total 0\n")


if __name__ == "__main__":
    unittest.main(verbosity=2)
