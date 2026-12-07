#pragma once
#include <string>
#include <vector>
#include <cstddef>
namespace infrastructure {
struct Config {
    std::string host;
    unsigned short port;
    std::size_t threads;
    std::size_t max_body_bytes;
    unsigned timeout_seconds;
    std::size_t window_size;
    double threshold;
    std::string journal_path;
    std::vector<std::string> sensor_ids;
};
Config load_config(const std::string& path);
}
