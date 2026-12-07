#pragma once
#include "domain/detector.hpp"
#include <json-c/json.h>
#include <memory>
#include <stdexcept>
#include <cmath>
#include <limits>
#include <cctype>

namespace adapters {
using Json = std::unique_ptr<json_object, decltype(&json_object_put)>;
inline Json parse_json(const std::string& text) {
    if (text.size() >= static_cast<std::size_t>(std::numeric_limits<int>::max()))
        throw std::invalid_argument("JSON too large");
    std::unique_ptr<json_tokener, decltype(&json_tokener_free)> tok(json_tokener_new(), json_tokener_free);
    if (!tok) throw std::runtime_error("Cannot allocate JSON parser");
    json_tokener_set_flags(tok.get(), JSON_TOKENER_STRICT | JSON_TOKENER_VALIDATE_UTF8);
    Json obj(json_tokener_parse_ex(tok.get(), text.c_str(), static_cast<int>(text.size() + 1)), json_object_put);
    auto end = json_tokener_get_parse_end(tok.get());
    if (json_tokener_get_error(tok.get()) != json_tokener_success || !obj ||
        !json_object_is_type(obj.get(), json_type_object)) throw std::invalid_argument("Invalid JSON object");
    for (; end < text.size(); ++end) if (!std::isspace(static_cast<unsigned char>(text[end])))
        throw std::invalid_argument("Trailing JSON data");
    return obj;
}
inline json_object* field(json_object* obj, const char* name) {
    json_object* value = nullptr;
    if (!json_object_object_get_ex(obj, name, &value)) throw std::invalid_argument(std::string("Missing field: ") + name);
    return value;
}
inline std::string string_field(json_object* obj, const char* name) {
    auto* v = field(obj, name);
    if (!json_object_is_type(v, json_type_string)) throw std::invalid_argument(std::string("Invalid string: ") + name);
    return {json_object_get_string(v), static_cast<std::size_t>(json_object_get_string_len(v))};
}
inline double number_field(json_object* obj, const char* name) {
    auto* v = field(obj, name);
    if (!json_object_is_type(v, json_type_double) && !json_object_is_type(v, json_type_int))
        throw std::invalid_argument(std::string("Invalid number: ") + name);
    double n = json_object_get_double(v);
    if (!std::isfinite(n)) throw std::invalid_argument("Number must be finite");
    return n;
}
inline domain::Measurement parse_measurement(json_object* obj) {
    if (json_object_object_length(obj) != 3) throw std::invalid_argument("Expected sensor_id, timestamp, value");
    return {string_field(obj, "sensor_id"), string_field(obj, "timestamp"), number_field(obj, "value")};
}
inline void put_string(json_object* obj, const char* key, const std::string& value) {
    json_object_object_add(obj, key, json_object_new_string_len(value.data(), static_cast<int>(value.size())));
}
inline std::string dump(json_object* obj) { return json_object_to_json_string_ext(obj, JSON_C_TO_STRING_PLAIN); }
inline std::string serialize(const domain::Result& r) {
    Json obj(json_object_new_object(), json_object_put);
    put_string(obj.get(), "measurement_id", r.measurement_id);
    put_string(obj.get(), "sensor_id", r.measurement.sensor_id);
    put_string(obj.get(), "timestamp", r.measurement.timestamp);
    json_object_object_add(obj.get(), "value", json_object_new_double(r.measurement.value));
    put_string(obj.get(), "status", r.detection.status);
    json_object_object_add(obj.get(), "threshold", json_object_new_double(r.threshold));
    json_object_object_add(obj.get(), "deviation", r.detection.deviation ? json_object_new_double(*r.detection.deviation) : nullptr);
    put_string(obj.get(), "deviation_status", r.detection.deviation_status);
    if (r.alert_id) {
        put_string(obj.get(), "alert_id", *r.alert_id);
        put_string(obj.get(), "delivery_status", "pending");
    } else {
        json_object_object_add(obj.get(), "alert_id", nullptr);
        json_object_object_add(obj.get(), "delivery_status", nullptr);
    }
    return dump(obj.get());
}
inline std::string error_json(const std::string& code, const std::string& message) {
    Json obj(json_object_new_object(), json_object_put);
    put_string(obj.get(), "code", code);
    put_string(obj.get(), "message", message);
    return dump(obj.get());
}
}
