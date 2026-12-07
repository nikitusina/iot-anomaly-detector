#include <boost/core/lightweight_test.hpp>
#include "domain/detector.hpp"
#include "application/process_measurement.hpp"
#include <cmath>
#include <limits>
#include <stdexcept>

namespace {
// Test double: no network or filesystem is needed for use-case tests.
class MemoryStore final : public domain::ResultStore {
public:
    std::vector<domain::Result> records;
    bool fail_write = false;
    void append(const domain::Result& result) override {
        if (fail_write) throw std::runtime_error("Simulated storage failure");
        records.push_back(result);
    }
    void replay(const std::function<void(const domain::Result&)>& consume) override {
        for (const auto& record : records) consume(record);
    }
};
domain::Measurement measurement(double value, std::string id = "A") {
    return {std::move(id), "2026-12-07T12:00:00Z", value};
}
struct Fixture {
    MemoryStore store;
    application::ProcessMeasurement use_case{{"A", "B"}, 3, 2.5, store};
    void seed() {
        use_case.execute(measurement(1));
        use_case.execute(measurement(2));
        use_case.execute(measurement(3));
    }
};
void normal_measurement() {
    // Arrange
    const std::deque<double> history{1, 2, 3};
    // Act
    const auto result = domain::detect(2, history, 3, 2.5);
    // Assert
    BOOST_TEST_EQ(result.status, "normal");
    BOOST_TEST(result.deviation.has_value());
    BOOST_TEST_EQ(result.deviation.value_or(-1), 0.0);
}
void high_outlier() {
    const std::deque<double> history{1, 2, 3};
    const auto result = domain::detect(5, history, 3, 2.5);
    BOOST_TEST_EQ(result.status, "anomaly");
    BOOST_TEST(std::abs(result.deviation.value_or(-1) - 3.0 / std::sqrt(2.0 / 3.0)) < 1e-12);
}
void low_outlier() {
    const std::deque<double> history{1, 2, 3};
    const auto result = domain::detect(-1, history, 3, 2.5);
    BOOST_TEST_EQ(result.status, "anomaly");
}
void threshold_boundary() {
    const std::deque<double> history{1, 3};
    const auto result = domain::detect(4.5, history, 2, 2.5);
    BOOST_TEST_EQ(result.status, "normal");
    BOOST_TEST_EQ(result.deviation.value_or(-1), 2.5);
}
void empty_history() {
    const std::deque<double> history;
    const auto result = domain::detect(2, history, 3, 2.5);
    BOOST_TEST_EQ(result.status, "warming_up");
    BOOST_TEST(!result.deviation.has_value());
}
void incomplete_history() {
    const std::deque<double> history{1, 2};
    const auto result = domain::detect(100, history, 3, 2.5);
    BOOST_TEST_EQ(result.status, "warming_up");
}
void zero_variance_normal() {
    const std::deque<double> history{2, 2, 2};
    const auto result = domain::detect(2, history, 3, 2.5);
    BOOST_TEST_EQ(result.status, "normal");
    BOOST_TEST_EQ(result.deviation_status, "zero_variance");
    BOOST_TEST(!result.deviation.has_value());
}
void zero_variance_anomaly() {
    const std::deque<double> history{2, 2, 2};
    const auto result = domain::detect(3, history, 3, 2.5);
    BOOST_TEST_EQ(result.status, "anomaly");
    BOOST_TEST_EQ(result.deviation_status, "zero_variance");
    BOOST_TEST(!result.deviation.has_value());
}
void invalid_window() {
    const std::deque<double> history{2};
    BOOST_TEST_THROWS(domain::detect(2, history, 1, 2.5), std::invalid_argument);
}
void invalid_threshold() {
    const std::deque<double> history{1, 2, 3};
    BOOST_TEST_THROWS(domain::detect(2, history, 3, 0), std::invalid_argument);
}
void valid_leap_day() {
    const domain::Measurement m{"A", "2024-02-29T12:00:00+03:00", 2};
    bool accepted = false;
    try { domain::validate_measurement(m); accepted = true; }
    catch (const std::invalid_argument&) {}
    BOOST_TEST(accepted);
}
void empty_sensor_id() {
    const auto m = measurement(2, "");
    BOOST_TEST_THROWS(domain::validate_measurement(m), std::invalid_argument);
}
void nan_value() {
    const auto m = measurement(std::numeric_limits<double>::quiet_NaN());
    BOOST_TEST_THROWS(domain::validate_measurement(m), std::invalid_argument);
}
void infinity_value() {
    const auto m = measurement(std::numeric_limits<double>::infinity());
    BOOST_TEST_THROWS(domain::validate_measurement(m), std::invalid_argument);
}
void nonexistent_date() {
    const domain::Measurement m{"A", "2026-02-29T12:00:00Z", 2};
    BOOST_TEST_THROWS(domain::validate_measurement(m), std::invalid_argument);
}
void missing_timezone() {
    const domain::Measurement m{"A", "2026-12-07T12:00:00", 2};
    BOOST_TEST_THROWS(domain::validate_measurement(m), std::invalid_argument);
}
void invalid_clock() {
    const domain::Measurement m{"A", "2026-12-07T24:00:00Z", 2};
    BOOST_TEST_THROWS(domain::validate_measurement(m), std::invalid_argument);
}
void invalid_offset() {
    const domain::Measurement m{"A", "2026-12-07T12:00:00+03:60", 2};
    BOOST_TEST_THROWS(domain::validate_measurement(m), std::invalid_argument);
}
void first_measurement() {
    Fixture f;
    const auto result = f.use_case.execute(measurement(1));
    BOOST_TEST_EQ(result.measurement_id, "m-1");
    BOOST_TEST_EQ(result.detection.status, "warming_up");
    BOOST_TEST_EQ(f.store.records.size(), 1U);
    BOOST_TEST(!result.alert_id.has_value());
}
void classification_before_insertion() {
    Fixture f; f.seed();
    const auto result = f.use_case.execute(measurement(5));
    BOOST_TEST_EQ(result.detection.status, "anomaly");
    BOOST_TEST_EQ(result.alert_id.value_or(""), "a-4");
}
void normal_has_no_alert() {
    Fixture f; f.seed();
    const auto result = f.use_case.execute(measurement(2));
    BOOST_TEST_EQ(result.detection.status, "normal");
    BOOST_TEST(!result.alert_id.has_value());
}
void independent_histories() {
    Fixture f; f.seed();
    const auto result = f.use_case.execute(measurement(100, "B"));
    BOOST_TEST_EQ(result.detection.status, "warming_up");
}
void bounded_window() {
    Fixture f;
    // The first sample must no longer influence [2, 2, 2].
    f.use_case.execute(measurement(100));
    f.use_case.execute(measurement(2));
    f.use_case.execute(measurement(2));
    f.use_case.execute(measurement(2));
    const auto result = f.use_case.execute(measurement(3));
    BOOST_TEST_EQ(result.detection.status, "anomaly");
    BOOST_TEST_EQ(result.detection.deviation_status, "zero_variance");
}
void unknown_sensor() {
    Fixture f;
    BOOST_TEST_THROWS(f.use_case.execute(measurement(2, "unknown")), std::invalid_argument);
    BOOST_TEST(f.store.records.empty());
    BOOST_TEST_EQ(f.use_case.metrics(), "measurements_processed_total 0\nanomalies_detected_total 0\n");
}
void invalid_input() {
    Fixture f; f.seed();
    const domain::Measurement invalid{"A", "invalid", 100};
    BOOST_TEST_THROWS(f.use_case.execute(invalid), std::invalid_argument);
    BOOST_TEST_EQ(f.store.records.size(), 3U);
}
void failed_write() {
    Fixture f; f.seed(); f.store.fail_write = true;
    BOOST_TEST_THROWS(f.use_case.execute(measurement(100)), std::runtime_error);
    BOOST_TEST_EQ(f.store.records.size(), 3U);
    BOOST_TEST_EQ(f.use_case.metrics(), "measurements_processed_total 3\nanomalies_detected_total 0\n");
}
void retry_after_failure() {
    Fixture f; f.seed(); f.store.fail_write = true;
    BOOST_TEST_THROWS(f.use_case.execute(measurement(100)), std::runtime_error);
    f.store.fail_write = false;
    const auto result = f.use_case.execute(measurement(5));
    BOOST_TEST_EQ(result.measurement_id, "m-4");
    BOOST_TEST_EQ(result.detection.status, "anomaly");
}
void metrics_count() {
    Fixture f; f.seed(); f.use_case.execute(measurement(5));
    const auto result = f.use_case.metrics();
    BOOST_TEST_EQ(result, "measurements_processed_total 4\nanomalies_detected_total 1\n");
}
void replay_restores_history() {
    Fixture f; f.seed();
    application::ProcessMeasurement restored({"A", "B"}, 3, 2.5, f.store);
    const auto result = restored.execute(measurement(5));
    BOOST_TEST_EQ(result.measurement_id, "m-4");
    BOOST_TEST_EQ(result.detection.status, "anomaly");
}
}

int main() {
    // Each named test creates fresh state; failures are reported by Boost.
    const std::pair<const char*, void(*)()> cases[] = {
        {"normal_measurement", normal_measurement}, {"high_outlier", high_outlier},
        {"low_outlier", low_outlier}, {"threshold_boundary", threshold_boundary},
        {"empty_history", empty_history}, {"incomplete_history", incomplete_history},
        {"zero_variance_normal", zero_variance_normal}, {"zero_variance_anomaly", zero_variance_anomaly},
        {"invalid_window", invalid_window}, {"invalid_threshold", invalid_threshold},
        {"valid_leap_day", valid_leap_day}, {"empty_sensor_id", empty_sensor_id},
        {"nan_value", nan_value}, {"infinity_value", infinity_value},
        {"nonexistent_date", nonexistent_date}, {"missing_timezone", missing_timezone},
        {"invalid_clock", invalid_clock}, {"invalid_offset", invalid_offset},
        {"first_measurement", first_measurement}, {"classification_before_insertion", classification_before_insertion},
        {"normal_has_no_alert", normal_has_no_alert}, {"independent_histories", independent_histories},
        {"bounded_window", bounded_window}, {"unknown_sensor", unknown_sensor},
        {"invalid_input", invalid_input}, {"failed_write", failed_write},
        {"retry_after_failure", retry_after_failure}, {"metrics_count", metrics_count},
        {"replay_restores_history", replay_restores_history}
    };
    for (const auto& [name, test] : cases) {
        std::cout << "Running " << name << '\n';
        try { test(); }
        catch (const std::exception& e) {
            std::cerr << name << ": " << e.what() << '\n';
            BOOST_ERROR("Unexpected exception");
        }
    }
    return boost::report_errors();
}
