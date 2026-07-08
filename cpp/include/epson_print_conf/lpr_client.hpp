#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace epson {

// Minimal RFC 1179 (LPR) / RAW (port 9100) print client.
// Ported from pyprintlpr.client.LprClient.
class LprClient {
public:
    // port may be a numeric port or the strings "LPR" (515) / "RAW" (9100).
    LprClient(std::string hostname, const std::string& port = "LPR",
              double timeout_seconds = 5.0, std::string queue = "PASSTHRU",
              std::string label = "");
    ~LprClient();

    LprClient(const LprClient&) = delete;
    LprClient& operator=(const LprClient&) = delete;

    // Opens the TCP connection. Throws std::runtime_error on failure.
    void connect();
    void disconnect();

    // Sends a payload; uses the LPR protocol when the port is 515.
    void send(const std::vector<std::uint8_t>& data);

private:
    void send_all(const std::uint8_t* data, std::size_t length);
    void send_lpr_command(std::uint8_t command_code,
                          const std::vector<std::string>& args);
    void print_lpr(const std::vector<std::uint8_t>& data);
    std::vector<std::uint8_t> create_control_file(const std::string& data_filename,
                                                  int job_number) const;

    std::string hostname_;
    std::string client_hostname_;
    std::string username_;
    std::string job_name_ = "LprClientJob";
    std::string queue_;
    std::string label_;
    int port_ = 515;
    double timeout_seconds_ = 5.0;

    std::intptr_t socket_ = -1;
    bool winsock_ready_ = false;
};

}  // namespace epson
