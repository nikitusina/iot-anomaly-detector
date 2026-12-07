#pragma once
#include "domain/ports.hpp"
#include <mutex>

namespace adapters {
class Journal final : public domain::ResultStore {
public:
    explicit Journal(std::string path);
    ~Journal() override;
    Journal(const Journal&) = delete;
    Journal& operator=(const Journal&) = delete;
    void append(const domain::Result& result) override;
    void replay(const std::function<void(const domain::Result&)>& consume) override;
private:
    std::string path_;
    int fd_;
    bool healthy_ = true;
    std::mutex mutex_;
};
class SyslogLogger final : public domain::Logger {
public:
    SyslogLogger();
    ~SyslogLogger() override;
    void error(const std::string& code, const std::string& message) noexcept override;
};
}
