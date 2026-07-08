#include "epson_print_conf/epson_printer.hpp"
#include "epson_print_conf/printer_config.hpp"

#include <iostream>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {

constexpr int kPrinterPorts[] = {9100, 515, 631};

bool port_open(const std::string& ip, int port) {
#ifdef _WIN32
    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == INVALID_SOCKET) {
        return false;
    }
    DWORD timeout = 1000;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
#else
    const int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        return false;
    }
    timeval timeout{1, 0};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<std::uint16_t>(port));
    inet_pton(AF_INET, ip.c_str(), &addr.sin_addr);

    const bool ok = connect(
#ifdef _WIN32
        sock,
#else
        sock,
#endif
        reinterpret_cast<sockaddr*>(&addr),
        sizeof(addr)) == 0;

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
    if (getnameinfo(reinterpret_cast<sockaddr*>(&addr), sizeof(addr), host, sizeof(host), nullptr, 0, 0) == 0) {
        return host;
    }
    return "Unknown";
}

std::optional<std::string> scan_ip(const std::string& ip) {
    for (const int port : kPrinterPorts) {
        if (port_open(ip, port)) {
            return ip;
        }
    }
    return std::nullopt;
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

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif

    std::string filter;
    if (argc > 1) {
        filter = argv[1];
    }

    std::vector<std::pair<std::string, std::string>> discovered;

    if (!filter.empty() && filter.find('.') != std::string::npos && filter.back() != '.') {
        if (const auto ip = scan_ip(filter)) {
            discovered.emplace_back(*ip, reverse_dns(*ip));
        }
    } else {
        for (const auto& local_ip : local_ipv4_addresses()) {
            if (!filter.empty() && local_ip.rfind(filter, 0) != 0) {
                continue;
            }
            const auto last_dot = local_ip.rfind('.');
            if (last_dot == std::string::npos) {
                continue;
            }
            const std::string prefix = local_ip.substr(0, last_dot + 1);
            std::vector<std::thread> workers;
            std::vector<std::pair<std::string, std::string>> partial;
            std::mutex mutex;

            for (int host = 1; host < 255; ++host) {
                workers.emplace_back([&, host]() {
                    const std::string ip = prefix + std::to_string(host);
                    if (const auto found = scan_ip(ip)) {
                        std::lock_guard<std::mutex> lock(mutex);
                        partial.emplace_back(*found, reverse_dns(*found));
                    }
                });
            }
            for (auto& worker : workers) {
                worker.join();
            }
            discovered.insert(discovered.end(), partial.begin(), partial.end());
        }
    }

    const auto db = epson::PrinterConfigDatabase::load_embedded_default();
    std::cout << "[\n";
    for (std::size_t i = 0; i < discovered.size(); ++i) {
        epson::EpsonPrinter printer(db, {}, discovered[i].first);
        std::string name;
        if (const auto info = printer.get_snmp_info("Model"); info.contains("Model")) {
            name = info["Model"].get<std::string>();
        }
        std::cout << "  {\"ip\": \"" << discovered[i].first
                  << "\", \"hostname\": \"" << discovered[i].second
                  << "\", \"name\": \"" << name << "\"}";
        if (i + 1 < discovered.size()) {
            std::cout << ',';
        }
        std::cout << '\n';
    }
    std::cout << "]\n";

#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}
