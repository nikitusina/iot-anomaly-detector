#include "domain/detector.hpp"
#include <cmath>
#include <limits>
#include <regex>
#include <stdexcept>

namespace domain {
void validate_measurement(const Measurement& m) {
    if (m.sensor_id.empty() || !std::isfinite(m.value)) {
        throw std::invalid_argument("Invalid sensor ID or value");
    }
    // Check the date, clock time and mandatory timezone in the API contract.
    static const std::regex pattern(
        R"(^([0-9]{4})-([0-9]{2})-([0-9]{2})[Tt]([0-9]{2}):([0-9]{2}):([0-9]{2})(\.[0-9]+)?([Zz]|[+-]([0-9]{2}):([0-9]{2}))$)");
    std::smatch parts;
    if (!std::regex_match(m.timestamp, parts, pattern)) {
        throw std::invalid_argument("Invalid timestamp");
    }
    const int year = std::stoi(parts[1]);
    const int month = std::stoi(parts[2]);
    const int day = std::stoi(parts[3]);
    const int hour = std::stoi(parts[4]);
    const int minute = std::stoi(parts[5]);
    const int second = std::stoi(parts[6]);
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    const int days[] = {31, leap ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12 || day < 1 || day > days[month - 1] ||
        hour > 23 || minute > 59 || second > 59 ||
        (parts[9].matched && (std::stoi(parts[9]) > 23 || std::stoi(parts[10]) > 59))) {
        throw std::invalid_argument("Invalid timestamp");
    }
}

Detection detect(double value, const std::deque<double>& history,
                 std::size_t window_size, double threshold) {
    if (window_size < 2 || !std::isfinite(threshold) || threshold <= 0 || !std::isfinite(value)) {
        throw std::invalid_argument("Invalid detector parameters");
    }
    if (history.size() < window_size) {
        return {"warming_up", std::nullopt, "warming_up"};
    }
    // Welford's algorithm avoids subtracting two nearly equal squares.
    long double mean = 0;
    long double m2 = 0;
    std::size_t count = 0;
    for (double sample : history) {
        const long double delta = sample - mean;
        mean += delta / ++count;
        m2 += delta * (sample - mean);
    }
    const long double deviation = std::abs(static_cast<long double>(value) - mean);
    const long double stddev = std::sqrt(m2 / count);
    if (stddev == 0) {
        return {deviation == 0 ? "normal" : "anomaly", std::nullopt, "zero_variance"};
    }
    const long double score = deviation / stddev;
    if (!std::isfinite(score) || score > std::numeric_limits<double>::max()) {
        throw std::runtime_error("Deviation is outside representable range");
    }
    return {score > threshold ? "anomaly" : "normal", static_cast<double>(score), "available"};
}
}
