#include "infrastructure/config.hpp"
#include "adapters/outbound/journal.hpp"
#include "adapters/inbound/http_server.hpp"
#include <cstdlib>
#include <iostream>
int main(int argc, char** argv) {
    adapters::SyslogLogger logger;
    try {
        if (argc != 2) {
            std::cerr << "Usage: anomaly_service <config.json>\n";
            return EXIT_FAILURE;
        }
        const auto config = infrastructure::load_config(argv[1]);
        adapters::Journal journal(config.journal_path);
        application::ProcessMeasurement use_case(config.sensor_ids, config.window_size, config.threshold, journal);
        adapters::run_http_server(config.host, config.port, config.threads, config.max_body_bytes,
                                  config.timeout_seconds, use_case, logger);
        return EXIT_SUCCESS;
    } catch (const std::exception& e) {
        logger.error("STARTUP_ERROR", e.what());
        std::cerr << "Service could not start; see syslog for details.\n";
        return EXIT_FAILURE;
    }
}
