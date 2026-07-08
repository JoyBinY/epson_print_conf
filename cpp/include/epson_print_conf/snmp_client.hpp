#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace epson {

struct SnmpValue {
    std::string tag;
    std::vector<std::uint8_t> octets;
    std::string printable;
};

class SnmpClient {
public:
    SnmpClient();
    ~SnmpClient();

    SnmpClient(const SnmpClient&) = delete;
    SnmpClient& operator=(const SnmpClient&) = delete;

    void set_target(const std::string& host, std::uint16_t port = 161);
    void set_timeout_ms(int timeout_ms);
    void set_retries(int retries);
    void set_community(const std::string& community);

    std::optional<SnmpValue> get(const std::string& oid);

private:
    bool ensure_socket();
    std::vector<std::uint8_t> encode_get_request(const std::string& oid) const;
    std::optional<SnmpValue> decode_get_response(
        const std::vector<std::uint8_t>& packet) const;

    std::string host_;
    std::uint16_t port_ = 161;
    int timeout_ms_ = 2000;
    int retries_ = 1;
    std::string community_ = "public";
    int request_id_ = 1;

#ifdef _WIN32
    std::uintptr_t socket_ = static_cast<std::uintptr_t>(-1);
    bool winsock_ready_ = false;
#else
    int socket_ = -1;
#endif
};

}  // namespace epson
