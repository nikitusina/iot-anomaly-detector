#include "application/process_measurement.hpp"
#include <limits>
#include <stdexcept>

namespace application {
ProcessMeasurement::ProcessMeasurement(std::vector<std::string> ids, std::size_t window_size,
                                       double threshold, domain::ResultStore& store)
    : window_size_(window_size), threshold_(threshold), store_(store) {
    for (const auto& id : ids) histories_.try_emplace(id);
    store_.replay([this](const auto& result) { restore(result); });
}
void ProcessMeasurement::restore(const domain::Result& r) {
    // Journal IDs are sequential, including after a restart.
    if (r.measurement_id != "m-" + std::to_string(processed_ + 1)) {
        throw std::runtime_error("Invalid journal sequence");
    }
    auto it = histories_.find(r.measurement.sensor_id);
    if (it == histories_.end()) throw std::runtime_error("Unknown sensor in journal");
    auto& history = it->second;
    history.push_back(r.measurement.value);
    if (history.size() > window_size_) history.pop_front();
    ++processed_;
    if (r.detection.status == "anomaly") ++anomalies_;
}
domain::Result ProcessMeasurement::execute(const domain::Measurement& m) {
    domain::validate_measurement(m);
    // Serialize the entire read-classify-persist-update operation, not only the write.
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = histories_.find(m.sensor_id);
    if (it == histories_.end()) throw std::invalid_argument("Unknown sensor ID");
    if (processed_ == std::numeric_limits<std::uint64_t>::max()) {
        throw std::runtime_error("Measurement ID space exhausted");
    }
    const auto sequence = std::to_string(processed_ + 1);
    auto& history = it->second;
    domain::Result result{"m-" + sequence, m,
        domain::detect(m.value, history, window_size_, threshold_), threshold_, std::nullopt};
    if (result.detection.status == "anomaly") result.alert_id = "a-" + sequence;
    // Allocate before persistence; roll back the in-memory change if writing fails.
    history.push_back(m.value);
    try { store_.append(result); }
    catch (...) { history.pop_back(); throw; }
    if (history.size() > window_size_) history.pop_front();
    ++processed_;
    if (result.alert_id) ++anomalies_;
    return result;
}
std::string ProcessMeasurement::metrics() {
    std::lock_guard<std::mutex> lock(mutex_);
    return "measurements_processed_total " + std::to_string(processed_) +
           "\nanomalies_detected_total " + std::to_string(anomalies_) + "\n";
}
}
