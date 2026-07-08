#include "epson_print_conf/discovery.hpp"

#include <atomic>
#include <mutex>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace epson {
namespace {

constexpr int kPrinterPorts[] = {9100, 515, 631};

bool port_open(const std::string& ip, int port, int timeout_ms) {
#ifdef _WIN32
    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == INVALID_SOCKET) {
        return false;
    }
    DWORD timeout = static_cast<DWORD>(timeout_ms);
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
#else
    const int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        return false;
    }
    timeval timeout{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<std::uint16_t>(port));
    inet_pton(AF_INET, ip.c_str(), &addr.sin_addr);

    const bool ok = connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0;

#ifdef _WIN32
    closesocket(sock);
#else
    close(sock);
#endif
    return ok;
}

std::string reverse_dns(const std::string& ip) {
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    inet_pton(AF_INET, ip.c_str(), &addr.sin_addr);
    char host[NI_MAXHOST]{};
    if (getnameinfo(reinterpret_cast<sockaddr*>(&addr), sizeof(addr),
                    host, sizeof(host), nullptr, 0, 0) == 0) {
        return host;
    }
    return "Unknown";
}

bool scan_ip(const std::string& ip) {
    for (const int port : kPrinterPorts) {
        if (port_open(ip, port, 500)) {
            return true;
        }
    }
    return false;
}

std::vector<std::string> local_ipv4_addresses() {
    std::vector<std::string> addresses;
    char hostname[256]{};
    if (gethostname(hostname, sizeof(hostname)) != 0) {
        return addresses;
    }
    addrinfo hints{};
    hints.ai_family = AF_INET;
    addrinfo* info = nullptr;
    if (getaddrinfo(hostname, nullptr, &hints, &info) != 0) {
        return addresses;
    }
    for (auto ptr = info; ptr != nullptr; ptr = ptr->ai_next) {
        char buffer[INET_ADDRSTRLEN]{};
        const auto* addr = reinterpret_cast<sockaddr_in*>(ptr->ai_addr);
        inet_ntop(AF_INET, &addr->sin_addr, buffer, sizeof(buffer));
        addresses.emplace_back(buffer);
    }
    freeaddrinfo(info);
    return addresses;
}

struct WinsockGuard {
    WinsockGuard() {
#ifdef _WIN32
        WSADATA wsa{};
        WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    }
    ~WinsockGuard() {
#ifdef _WIN32
        WSACleanup();
#endif
    }
};

}  // namespace

std::vector<DiscoveredPrinter> discover_printers(
    const std::string& filter,
    const std::function<void(int, int)>& progress) {
    WinsockGuard guard;
    std::vector<DiscoveredPrinter> discovered;

    const bool is_full_ip = !filter.empty() &&
        filter.find('.') != std::string::npos && filter.back() != '.';

    if (is_full_ip) {
        if (progress) {
            progress(0, 1);
        }
        if (scan_ip(filter)) {
            discovered.push_back({filter, reverse_dns(filter)});
        }
        if (progress) {
            progress(1, 1);
        }
        return discovered;
    }

    for (const auto& local_ip : local_ipv4_addresses()) {
        if (!filter.empty() && local_ip.rfind(filter, 0) != 0) {
            continue;
        }
        const auto last_dot = local_ip.rfind('.');
        if (last_dot == std::string::npos) {
            continue;
        }
        const std::string prefix = local_ip.substr(0, last_dot + 1);

        std::mutex mutex;
        std::atomic<int> done{0};
        const int total = 254;
        std::vector<std::thread> workers;
        workers.reserve(total);

        for (int host = 1; host < 255; ++host) {
            workers.emplace_back([&, host]() {
                const std::string ip = prefix + std::to_string(host);
                if (scan_ip(ip)) {
                    std::lock_guard<std::mutex> lock(mutex);
                    discovered.push_back({ip, reverse_dns(ip)});
                }
                const int current = ++done;
                if (progress) {
                    std::lock_guard<std::mutex> lock(mutex);
                    progress(current, total);
                }
            });
        }
        for (auto& worker : workers) {
            worker.join();
        }
    }
    return discovered;
}

}  // namespace epson
