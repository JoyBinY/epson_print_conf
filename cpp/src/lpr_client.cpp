#include "epson_print_conf/lpr_client.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <random>
#include <stdexcept>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using socket_t = SOCKET;
constexpr socket_t kInvalidSocket = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
using socket_t = int;
constexpr socket_t kInvalidSocket = -1;
#endif

namespace epson {
namespace {

int resolve_port(const std::string& port) {
    std::string upper;
    upper.reserve(port.size());
    for (const char c : port) {
        upper.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    if (upper == "LPR") return 515;
    if (upper == "RAW") return 9100;
    try {
        return std::stoi(port);
    } catch (...) {
        return 9100;
    }
}

std::string local_hostname() {
    char buffer[256] = {0};
    if (gethostname(buffer, sizeof(buffer) - 1) == 0) {
        return std::string(buffer);
    }
    return "localhost";
}

std::string current_user() {
    const char* candidates[] = {"USERNAME", "USER", "LOGNAME"};
    for (const char* name : candidates) {
        const char* value = std::getenv(name);
        if (value != nullptr && value[0] != '\0') {
            return std::string(value);
        }
    }
    return "user";
}

}  // namespace

LprClient::LprClient(std::string hostname, const std::string& port,
                     double timeout_seconds, std::string queue, std::string label)
    : hostname_(std::move(hostname)),
      queue_(std::move(queue)),
      label_(std::move(label)),
      port_(resolve_port(port)),
      timeout_seconds_(timeout_seconds) {
    client_hostname_ = local_hostname();
    username_ = current_user();
#ifdef _WIN32
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) {
        winsock_ready_ = true;
    }
#endif
}

LprClient::~LprClient() {
    disconnect();
#ifdef _WIN32
    if (winsock_ready_) {
        WSACleanup();
    }
#endif
}

void LprClient::connect() {
    socket_t sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == kInvalidSocket) {
        throw std::runtime_error("failed to create socket");
    }

    const int timeout_ms = static_cast<int>(timeout_seconds_ * 1000.0);
#ifdef _WIN32
    DWORD tv = static_cast<DWORD>(timeout_ms);
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));
#else
    struct timeval tv;
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif

    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<std::uint16_t>(port_));
    if (inet_pton(AF_INET, hostname_.c_str(), &addr.sin_addr) != 1) {
        struct addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        struct addrinfo* result = nullptr;
        if (getaddrinfo(hostname_.c_str(), nullptr, &hints, &result) != 0 || result == nullptr) {
#ifdef _WIN32
            closesocket(sock);
#else
            ::close(sock);
#endif
            throw std::runtime_error("failed to resolve host: " + hostname_);
        }
        addr.sin_addr = reinterpret_cast<struct sockaddr_in*>(result->ai_addr)->sin_addr;
        freeaddrinfo(result);
    }

    if (::connect(sock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
#ifdef _WIN32
        closesocket(sock);
#else
        ::close(sock);
#endif
        throw std::runtime_error("failed to connect to " + hostname_);
    }

    socket_ = static_cast<std::intptr_t>(sock);
}

void LprClient::disconnect() {
    if (socket_ == -1) {
        return;
    }
    socket_t sock = static_cast<socket_t>(socket_);
#ifdef _WIN32
    shutdown(sock, SD_BOTH);
    closesocket(sock);
#else
    shutdown(sock, SHUT_RDWR);
    ::close(sock);
#endif
    socket_ = -1;
}

void LprClient::send_all(const std::uint8_t* data, std::size_t length) {
    if (socket_ == -1) {
        throw std::runtime_error("not connected to printer");
    }
    socket_t sock = static_cast<socket_t>(socket_);
    std::size_t sent = 0;
    while (sent < length) {
        const int chunk = ::send(sock, reinterpret_cast<const char*>(data + sent),
                                 static_cast<int>(length - sent), 0);
        if (chunk <= 0) {
            throw std::runtime_error("failed to send data to printer");
        }
        sent += static_cast<std::size_t>(chunk);
    }
}

void LprClient::send_lpr_command(std::uint8_t command_code,
                                 const std::vector<std::string>& args) {
    if (socket_ == -1) {
        throw std::runtime_error("not connected to printer");
    }
    std::vector<std::uint8_t> command;
    command.push_back(command_code);
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (i > 0) {
            command.push_back(' ');
        }
        command.insert(command.end(), args[i].begin(), args[i].end());
    }
    command.push_back('\n');
    send_all(command.data(), command.size());

    socket_t sock = static_cast<socket_t>(socket_);
    char response = 0;
    const int received = ::recv(sock, &response, 1, 0);
    if (received != 1 || response != 0) {
        throw std::runtime_error("LPR command failed");
    }
}

std::vector<std::uint8_t> LprClient::create_control_file(const std::string& data_filename,
                                                         int job_number) const {
    (void)job_number;
    std::vector<std::string> lines;
    lines.push_back("H" + client_hostname_);
    lines.push_back("P" + username_);
    lines.push_back("J" + job_name_);
    lines.push_back("C" + client_hostname_);
    if (!label_.empty()) {
        lines.push_back("N" + label_);
    } else {
        lines.push_back("N" + job_name_);
    }
    lines.push_back("l" + data_filename);
    lines.push_back("U" + data_filename);

    std::vector<std::uint8_t> content;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        content.insert(content.end(), lines[i].begin(), lines[i].end());
        content.push_back('\n');
    }
    return content;
}

void LprClient::print_lpr(const std::vector<std::uint8_t>& data) {
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dist(0, 999);
    const int job_number = dist(gen);

    char job_str[4];
    std::snprintf(job_str, sizeof(job_str), "%03d", job_number);
    const std::string control_filename = "cfA" + std::string(job_str) + client_hostname_;
    const std::string data_filename = "dfA" + std::string(job_str) + client_hostname_;

    socket_t sock = static_cast<socket_t>(socket_);

    try {
        send_lpr_command(2, {queue_});

        const std::vector<std::uint8_t> control = create_control_file(data_filename, job_number);
        send_lpr_command(2, {std::to_string(control.size()), control_filename});

        std::vector<std::uint8_t> control_payload = control;
        control_payload.push_back(0x00);
        send_all(control_payload.data(), control_payload.size());

        char response = 0;
        if (::recv(sock, &response, 1, 0) != 1 || response != 0) {
            throw std::runtime_error("control file rejected");
        }

        send_lpr_command(3, {std::to_string(data.size()), data_filename});

        std::vector<std::uint8_t> data_payload = data;
        data_payload.push_back(0x00);
        send_all(data_payload.data(), data_payload.size());

        if (::recv(sock, &response, 1, 0) != 1 || response != 0) {
            throw std::runtime_error("data file rejected");
        }
    } catch (...) {
        try {
            std::vector<std::uint8_t> abort_cmd{0x01};
            abort_cmd.insert(abort_cmd.end(), queue_.begin(), queue_.end());
            abort_cmd.push_back('\n');
            send_all(abort_cmd.data(), abort_cmd.size());
        } catch (...) {
        }
        throw;
    }
}

void LprClient::send(const std::vector<std::uint8_t>& data) {
    if (socket_ == -1) {
        throw std::runtime_error("not connected to printer");
    }
    if (port_ == 515) {
        try {
            print_lpr(data);
        } catch (...) {
            send_all(data.data(), data.size());
        }
    } else {
        send_all(data.data(), data.size());
    }
}

}  // namespace epson
