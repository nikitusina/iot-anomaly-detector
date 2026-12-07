#pragma once
#include "application/process_measurement.hpp"
#include <string>
#include <cstddef>
namespace adapters {
void run_http_server(const std::string& host, unsigned short port, std::size_t threads,
                     std::size_t max_body_bytes, unsigned timeout_seconds,
                     application::ProcessMeasurement& use_case, domain::Logger& logger);
}
