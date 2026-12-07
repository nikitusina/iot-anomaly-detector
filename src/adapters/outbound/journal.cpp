#include "adapters/outbound/journal.hpp"
#include "adapters/json.hpp"
#include <fcntl.h>
#include <unistd.h>
#include <sys/file.h>
#include <syslog.h>
#include <cerrno>
#include <fstream>
#include <system_error>

namespace adapters {
namespace {
std::system_error io_error(const char* operation) {
    return std::system_error(errno, std::generic_category(), operation);
}
}
Journal::Journal(std::string path) : path_(std::move(path)),
    fd_(::open(path_.c_str(), O_CREAT | O_RDWR | O_APPEND | O_CLOEXEC, 0640)) {
    if (fd_ < 0) throw io_error("Open journal");
    if (::flock(fd_, LOCK_EX | LOCK_NB) != 0) {
        auto error = io_error("Lock journal");
        ::close(fd_);
        throw error;
    }
}
Journal::~Journal() { ::close(fd_); }
void Journal::append(const domain::Result& result) {
    const std::string line = serialize(result) + '\n';
    std::lock_guard<std::mutex> lock(mutex_);
    if (!healthy_) throw std::runtime_error("Journal requires recovery");
    const auto start = ::lseek(fd_, 0, SEEK_END);
    if (start < 0) throw io_error("Seek journal");
    try {
        std::size_t written = 0;
        while (written < line.size()) {
            const auto n = ::write(fd_, line.data() + written, line.size() - written);
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) throw io_error("Write journal");
            if (n == 0) throw std::runtime_error("Incomplete journal write");
            written += static_cast<std::size_t>(n);
        }
        if (::fsync(fd_) != 0) throw io_error("Sync journal");
    } catch (...) {
        // Never acknowledge a failed write; restore the previous complete journal.
        if (::ftruncate(fd_, start) != 0 || ::fsync(fd_) != 0) healthy_ = false;
        throw;
    }
}
void Journal::replay(const std::function<void(const domain::Result&)>& consume) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::ifstream input(path_);
    if (!input) throw std::runtime_error("Cannot read journal");
    std::string line;
    off_t complete = 0;
    while (std::getline(input, line)) {
        // A crash can leave a final record without its newline. It was not acknowledged.
        if (input.eof()) {
            if (::ftruncate(fd_, complete) != 0 || ::fsync(fd_) != 0) throw io_error("Repair journal tail");
            break;
        }
        auto obj = parse_json(line);
        auto* j = obj.get();
        domain::Measurement m{string_field(j, "sensor_id"), string_field(j, "timestamp"), number_field(j, "value")};
        domain::validate_measurement(m);
        domain::Detection d{string_field(j, "status"), std::nullopt, string_field(j, "deviation_status")};
        if (field(j, "deviation")) d.deviation = number_field(j, "deviation");
        std::optional<std::string> alert;
        if (field(j, "alert_id")) alert = string_field(j, "alert_id");
        consume({string_field(j, "measurement_id"), m, d, number_field(j, "threshold"), alert});
        complete += static_cast<off_t>(line.size() + 1);
    }
    if (input.bad() || (input.fail() && !input.eof())) throw std::runtime_error("Journal read failed");
}
SyslogLogger::SyslogLogger() { ::openlog("anomaly_service", LOG_PID, LOG_USER); }
SyslogLogger::~SyslogLogger() { ::closelog(); }
void SyslogLogger::error(const std::string& code, const std::string& message) noexcept {
    ::syslog(LOG_ERR, "code=%s message=%s", code.c_str(), message.c_str());
}
}
