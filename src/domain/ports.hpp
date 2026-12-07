#pragma once
#include "domain/detector.hpp"
#include <cstdint>
#include <functional>
#include <string>

namespace domain {
class ResultStore {
public:
    virtual ~ResultStore() = default;
    virtual void append(const Result& result) = 0;
    virtual void replay(const std::function<void(const Result&)>& consume) = 0;
};
class Logger {
public:
    virtual ~Logger() = default;
    virtual void error(const std::string& code, const std::string& message) noexcept = 0;
};
}
