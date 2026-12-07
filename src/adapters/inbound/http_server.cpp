#include "adapters/inbound/http_server.hpp"
#include "adapters/json.hpp"
#include <boost/asio.hpp>
#include <boost/beast.hpp>
#include <chrono>
#include <thread>
#include <csignal>
#include <vector>

namespace adapters {
namespace net = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
using tcp = net::ip::tcp;
namespace {
using Request = http::request<http::string_body>;
using Response = http::response<http::string_body>;
Response response(http::status status, unsigned version, std::string body, const char* type = "application/json") {
    Response out{status, version};
    out.set(http::field::content_type, type);
    out.keep_alive(false);
    out.body() = std::move(body);
    out.prepare_payload();
    return out;
}
class Controller {
public:
    Controller(application::ProcessMeasurement& use_case, domain::Logger& logger)
        : use_case_(use_case), logger_(logger) {}
    Response handle(const Request& req) {
        try {
            if (req.target() == "/metrics" && req.method() == http::verb::get)
                return response(http::status::ok, req.version(), use_case_.metrics(), "text/plain");
            if (req.target() != "/measurements")
                return response(http::status::not_found, req.version(), error_json("NOT_FOUND", "Unknown endpoint"));
            if (req.method() != http::verb::post) {
                auto out = response(http::status::method_not_allowed, req.version(), error_json("METHOD_NOT_ALLOWED", "Use POST"));
                out.set(http::field::allow, "POST");
                return out;
            }
            const auto type = req[http::field::content_type];
            auto media = type.substr(0, type.find(';'));
            while (!media.empty() && media.back() == ' ') media.remove_suffix(1);
            if (!beast::iequals(media, "application/json")) throw std::invalid_argument("Expected application/json");
            const auto json = parse_json(req.body());
            const auto measurement = parse_measurement(json.get());
            return response(http::status::ok, req.version(), serialize(use_case_.execute(measurement)));
        } catch (const std::invalid_argument& e) {
            logger_.error("INVALID_MEASUREMENT", e.what());
            return response(http::status::bad_request, req.version(), error_json("INVALID_MEASUREMENT", "Invalid measurement"));
        } catch (const std::exception& e) {
            logger_.error("INTERNAL_ERROR", e.what());
            return response(http::status::internal_server_error, req.version(), error_json("INTERNAL_ERROR", "Processing failed"));
        }
    }
private:
    application::ProcessMeasurement& use_case_;
    domain::Logger& logger_;
};
class Session : public std::enable_shared_from_this<Session> {
public:
    Session(tcp::socket socket, Controller& controller, domain::Logger& logger,
            std::size_t max_body, unsigned timeout)
        : stream_(std::move(socket)), controller_(controller), logger_(logger), timeout_(timeout) {
        parser_.body_limit(max_body);
    }
    void start() {
        stream_.expires_after(std::chrono::seconds(timeout_));
        http::async_read(stream_, buffer_, parser_, [self = shared_from_this()](beast::error_code ec, std::size_t) {
            if (ec) {
                if (ec != http::error::end_of_stream && ec != net::error::operation_aborted) {
                    self->logger_.error("HTTP_READ_ERROR", ec.message());
                    if (ec == http::error::body_limit) self->send(response(http::status::bad_request, 11, error_json("INVALID_MEASUREMENT", "Request body too large")));
                }
                return;
            }
            self->send(self->controller_.handle(self->parser_.get()));
        });
    }
private:
    beast::tcp_stream stream_;
    beast::flat_buffer buffer_;
    http::request_parser<http::string_body> parser_;
    Controller& controller_;
    domain::Logger& logger_;
    unsigned timeout_;
    void send(Response result) {
        auto out = std::make_shared<Response>(std::move(result));
        stream_.expires_after(std::chrono::seconds(timeout_));
        http::async_write(stream_, *out, [self = shared_from_this(), out](beast::error_code ec, std::size_t) {
            if (ec) self->logger_.error("HTTP_WRITE_ERROR", ec.message());
            beast::error_code ignored;
            self->stream_.socket().shutdown(tcp::socket::shutdown_send, ignored);
        });
    }
};
class Listener {
public:
    Listener(net::io_context& context, const tcp::endpoint& endpoint, Controller& controller,
             domain::Logger& logger, std::size_t max_body, unsigned timeout)
        : acceptor_(context, endpoint), controller_(controller), logger_(logger), max_body_(max_body), timeout_(timeout) {}
    void start() {
        acceptor_.async_accept([this](beast::error_code ec, tcp::socket socket) {
            if (!ec) std::make_shared<Session>(std::move(socket), controller_, logger_, max_body_, timeout_)->start();
            else if (ec == net::error::operation_aborted) return;
            else logger_.error("HTTP_ACCEPT_ERROR", ec.message());
            start();
        });
    }
private:
    tcp::acceptor acceptor_;
    Controller& controller_;
    domain::Logger& logger_;
    std::size_t max_body_;
    unsigned timeout_;
};
}
void run_http_server(const std::string& host, unsigned short port, std::size_t threads,
                     std::size_t max_body, unsigned timeout, application::ProcessMeasurement& use_case,
                     domain::Logger& logger) {
    net::io_context context(static_cast<int>(threads));
    Controller controller(use_case, logger);
    Listener listener(context, {net::ip::make_address(host), port}, controller, logger, max_body, timeout);
    net::signal_set signals(context, SIGINT, SIGTERM);
    signals.async_wait([&context](const beast::error_code& ec, int) { if (!ec) context.stop(); });
    listener.start();
    std::vector<std::thread> workers;
    auto run = [&] {
        try { context.run(); }
        catch (const std::exception& e) { logger.error("SERVER_ERROR", e.what()); context.stop(); }
    };
    try {
        for (std::size_t i = 1; i < threads; ++i) workers.emplace_back(run);
        run();
    } catch (...) {
        context.stop();
        for (auto& worker : workers) worker.join();
        throw;
    }
    for (auto& worker : workers) worker.join();
}
}
