#pragma once
#include "domain/ports.hpp"
#include <mutex>
#include <unordered_map>
#include <vector>

namespace application {
class ProcessMeasurement {
public:
    ProcessMeasurement(std::vector<std::string> sensor_ids, std::size_t window_size,
                       double threshold, domain::ResultStore& store);
    domain::Result execute(const domain::Measurement& measurement);
    std::string metrics();
private:
    std::unordered_map<std::string, std::deque<double>> histories_;
    std::size_t window_size_;
    double threshold_;
    domain::ResultStore& store_;
    std::mutex mutex_;
    std::uint64_t processed_ = 0;
    std::uint64_t anomalies_ = 0;
    void restore(const domain::Result& result);
};
}
