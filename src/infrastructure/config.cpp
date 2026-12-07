#include "infrastructure/config.hpp"
#include "adapters/json.hpp"
#include <fstream>
#include <sstream>
#include <unordered_set>
#include <limits>
#include <cstdint>
namespace infrastructure {
namespace {
std::size_t positive_integer(json_object* obj, const char* key, std::size_t max) {
    auto* v = adapters::field(obj, key);
    if (!json_object_is_type(v, json_type_int)) throw std::invalid_argument(std::string("Invalid config: ") + key);
    auto n = json_object_get_int64(v);
    if (n <= 0 || static_cast<std::uint64_t>(n) > max) throw std::invalid_argument(std::string("Invalid config: ") + key);
    return static_cast<std::size_t>(n);
}
}
Config load_config(const std::string& path) {
    std::ifstream file(path);
    if (!file) throw std::runtime_error("Cannot open configuration");
    std::ostringstream contents;
    contents << file.rdbuf();
    if (file.bad() || contents.bad()) throw std::runtime_error("Cannot read configuration");
    auto root = adapters::parse_json(contents.str());
    auto* obj = root.get();
    Config c{};
    c.host = adapters::string_field(obj, "host");
    c.port = static_cast<unsigned short>(positive_integer(obj, "port", 65535));
    c.threads = positive_integer(obj, "threads", std::numeric_limits<int>::max());
    c.max_body_bytes = positive_integer(obj, "max_body_bytes", std::numeric_limits<int>::max() - 1);
    c.timeout_seconds = static_cast<unsigned>(positive_integer(obj, "timeout_seconds", std::numeric_limits<unsigned>::max()));
    c.window_size = positive_integer(obj, "window_size", std::numeric_limits<std::size_t>::max());
    c.threshold = adapters::number_field(obj, "threshold");
    c.journal_path = adapters::string_field(obj, "journal_path");
    if (c.window_size < 2 || c.threshold <= 0 || c.host.empty() || c.journal_path.empty())
        throw std::invalid_argument("Invalid configuration values");
    auto* ids = adapters::field(obj, "sensor_ids");
    if (!json_object_is_type(ids, json_type_array) || json_object_array_length(ids) == 0)
        throw std::invalid_argument("Missing sensor registry");
    std::unordered_set<std::string> unique;
    for (std::size_t i = 0; i < json_object_array_length(ids); ++i) {
        auto* item = json_object_array_get_idx(ids, i);
        if (!json_object_is_type(item, json_type_string)) throw std::invalid_argument("Invalid sensor registry");
        std::string id(json_object_get_string(item), static_cast<std::size_t>(json_object_get_string_len(item)));
        if (id.empty() || !unique.insert(id).second) throw std::invalid_argument("Empty or repeated sensor ID");
        c.sensor_ids.push_back(std::move(id));
    }
    return c;
}
}
