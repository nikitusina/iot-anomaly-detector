#pragma once
#include <deque>
#include <optional>
#include <string>
#include <cstddef>

namespace domain {
struct Measurement {
    std::string sensor_id;
    std::string timestamp;
    double value;
};
struct Detection {
    std::string status;
    std::optional<double> deviation;
    std::string deviation_status;
};
struct Result {
    std::string measurement_id;
    Measurement measurement;
    Detection detection;
    double threshold;
    std::optional<std::string> alert_id;
};
void validate_measurement(const Measurement& measurement);
Detection detect(double value, const std::deque<double>& history,
                 std::size_t window_size, double threshold);
}
