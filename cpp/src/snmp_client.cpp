#include "epson_print_conf/snmp_client.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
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

constexpr std::uint8_t kTagInteger = 0x02;
constexpr std::uint8_t kTagOctetString = 0x04;
constexpr std::uint8_t kTagNull = 0x05;
constexpr std::uint8_t kTagOid = 0x06;
constexpr std::uint8_t kTagSequence = 0x30;
constexpr std::uint8_t kTagGetRequest = 0xA0;

void append_length(std::vector<std::uint8_t>& out, std::size_t length) {
    if (length < 0x80) {
        out.push_back(static_cast<std::uint8_t>(length));
        return;
    }
    std::vector<std::uint8_t> bytes;
    auto value = length;
    while (value > 0) {
        bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
        value >>= 8;
    }
    out.push_back(static_cast<std::uint8_t>(0x80 | bytes.size()));
    for (auto it = bytes.rbegin(); it != bytes.rend(); ++it) {
        out.push_back(*it);
    }
}

void append_integer(std::vector<std::uint8_t>& out, int value) {
    std::vector<std::uint8_t> encoded;
    std::uint32_t v = static_cast<std::uint32_t>(value);
    do {
        encoded.push_back(static_cast<std::uint8_t>(v & 0xFF));
        v >>= 8;
    } while (v > 0);
    if (encoded.empty()) {
        encoded.push_back(0);
    }
    if (encoded.back() & 0x80) {
        encoded.push_back(0);
    }
    std::reverse(encoded.begin(), encoded.end());
    out.push_back(kTagInteger);
    append_length(out, encoded.size());
    out.insert(out.end(), encoded.begin(), encoded.end());
}

void append_octet_string(std::vector<std::uint8_t>& out, const std::string& value) {
    out.push_back(kTagOctetString);
    append_length(out, value.size());
    out.insert(out.end(), value.begin(), value.end());
}

void append_null(std::vector<std::uint8_t>& out) {
    out.push_back(kTagNull);
    out.push_back(0);
}

void append_oid(std::vector<std::uint8_t>& out, const std::string& oid_text) {
    std::vector<int> parts;
    std::size_t start = 0;
    while (start < oid_text.size()) {
        const auto dot = oid_text.find('.', start);
        const auto token = oid_text.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
        parts.push_back(std::stoi(token));
        if (dot == std::string::npos) {
            break;
        }
        start = dot + 1;
    }
    if (parts.size() < 2) {
        throw std::runtime_error("invalid OID");
    }

    std::vector<std::uint8_t> body;
    body.push_back(static_cast<std::uint8_t>(parts[0] * 40 + parts[1]));
    for (std::size_t i = 2; i < parts.size(); ++i) {
        int value = parts[i];
        std::vector<std::uint8_t> subid;
        subid.push_back(static_cast<std::uint8_t>(value & 0x7F));
        value >>= 7;
        while (value > 0) {
            subid.push_back(static_cast<std::uint8_t>(0x80 | (value & 0x7F)));
            value >>= 7;
        }
        for (auto it = subid.rbegin(); it != subid.rend(); ++it) {
            body.push_back(*it);
        }
    }

    out.push_back(kTagOid);
    append_length(out, body.size());
    out.insert(out.end(), body.begin(), body.end());
}

void append_sequence(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& content) {
    out.push_back(kTagSequence);
    append_length(out, content.size());
    out.insert(out.end(), content.begin(), content.end());
}

bool read_length(const std::vector<std::uint8_t>& data, std::size_t& pos, std::size_t& length) {
    if (pos >= data.size()) {
        return false;
    }
    const std::uint8_t first = data[pos++];
    if ((first & 0x80) == 0) {
        length = first;
        return true;
    }
    const std::size_t count = first & 0x7F;
    if (pos + count > data.size()) {
        return false;
    }
    length = 0;
    for (std::size_t i = 0; i < count; ++i) {
        length = (length << 8) | data[pos++];
    }
    return true;
}

bool skip_value(const std::vector<std::uint8_t>& data, std::size_t& pos) {
    if (pos >= data.size()) {
        return false;
    }
    ++pos;
    std::size_t length = 0;
    if (!read_length(data, pos, length)) {
        return false;
    }
    if (pos + length > data.size()) {
        return false;
    }
    pos += length;
    return true;
}

std::optional<SnmpValue> extract_octet_string(const std::vector<std::uint8_t>& data) {
    std::size_t pos = 0;
    if (data.empty() || data[pos++] != kTagSequence) {
        return std::nullopt;
    }
    std::size_t seq_len = 0;
    if (!read_length(data, pos, seq_len) || pos + seq_len > data.size()) {
        return std::nullopt;
    }
    const std::size_t seq_end = pos + seq_len;

    if (!skip_value(data, pos)) {
        return std::nullopt;
    }
    if (!skip_value(data, pos)) {
        return std::nullopt;
    }
    if (pos >= seq_end || data[pos++] != kTagGetRequest) {
        return std::nullopt;
    }
    std::size_t pdu_len = 0;
    if (!read_length(data, pos, pdu_len) || pos + pdu_len > data.size()) {
        return std::nullopt;
    }
    const std::size_t pdu_end = pos + pdu_len;
    for (int i = 0; i < 3; ++i) {
        if (!skip_value(data, pos)) {
            return std::nullopt;
        }
    }
    if (pos >= pdu_end || data[pos++] != kTagSequence) {
        return std::nullopt;
    }
    std::size_t varbinds_len = 0;
    if (!read_length(data, pos, varbinds_len) || pos + varbinds_len > pdu_end) {
        return std::nullopt;
    }
    const std::size_t varbinds_end = pos + varbinds_len;
    if (pos >= varbinds_end || data[pos++] != kTagSequence) {
        return std::nullopt;
    }
    std::size_t vb_len = 0;
    if (!read_length(data, pos, vb_len) || pos + vb_len > varbinds_end) {
        return std::nullopt;
    }
    if (!skip_value(data, pos)) {
        return std::nullopt;
    }
    if (pos >= varbinds_end) {
        return std::nullopt;
    }
    const std::uint8_t value_tag = data[pos++];
    std::size_t value_len = 0;
    if (!read_length(data, pos, value_len) || pos + value_len > varbinds_end) {
        return std::nullopt;
    }

    SnmpValue result;
    if (value_tag == kTagOctetString) {
        result.tag = "OctetString";
        result.octets.assign(data.begin() + static_cast<long>(pos),
                             data.begin() + static_cast<long>(pos + value_len));
        result.printable.assign(result.octets.begin(), result.octets.end());
        return result;
    }
    if (value_tag == kTagInteger) {
        result.tag = "Integer";
        int value = 0;
        for (std::size_t i = 0; i < value_len; ++i) {
            value = (value << 8) | data[pos + i];
        }
        result.printable = std::to_string(value);
        return result;
    }
  result.tag = "Unknown";
  result.printable.assign(data.begin() + static_cast<long>(pos),
                          data.begin() + static_cast<long>(pos + value_len));
    return result;
}

}  // namespace

SnmpClient::SnmpClient() {
#ifdef _WIN32
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) {
        winsock_ready_ = true;
    }
#endif
}

SnmpClient::~SnmpClient() {
#ifdef _WIN32
    if (socket_ != static_cast<std::uintptr_t>(kInvalidSocket)) {
        closesocket(static_cast<socket_t>(socket_));
    }
    if (winsock_ready_) {
        WSACleanup();
    }
#else
    if (socket_ != kInvalidSocket) {
        close(socket_);
    }
#endif
}

void SnmpClient::set_target(const std::string& host, std::uint16_t port) {
    host_ = host;
    port_ = port;
#ifdef _WIN32
    if (socket_ != static_cast<std::uintptr_t>(kInvalidSocket)) {
        closesocket(static_cast<socket_t>(socket_));
        socket_ = static_cast<std::uintptr_t>(kInvalidSocket);
    }
#else
    if (socket_ != kInvalidSocket) {
        close(socket_);
        socket_ = kInvalidSocket;
    }
#endif
}

void SnmpClient::set_timeout_ms(int timeout_ms) { timeout_ms_ = timeout_ms; }
void SnmpClient::set_retries(int retries) { retries_ = retries; }
void SnmpClient::set_community(const std::string& community) { community_ = community; }

bool SnmpClient::ensure_socket() {
#ifdef _WIN32
    if (socket_ != static_cast<std::uintptr_t>(kInvalidSocket)) {
        return true;
    }
    socket_ = static_cast<std::uintptr_t>(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
    return socket_ != static_cast<std::uintptr_t>(kInvalidSocket);
#else
    if (socket_ != kInvalidSocket) {
        return true;
    }
    socket_ = socket(AF_INET, SOCK_DGRAM, 0);
    return socket_ != kInvalidSocket;
#endif
}

std::vector<std::uint8_t> SnmpClient::encode_get_request(const std::string& oid) const {
    std::vector<std::uint8_t> varbind;
    append_oid(varbind, oid);
    append_null(varbind);
    std::vector<std::uint8_t> varbinds;
    append_sequence(varbinds, varbind);

    std::vector<std::uint8_t> pdu;
    append_integer(pdu, request_id_);
    append_integer(pdu, 0);
    append_integer(pdu, 0);
    append_sequence(pdu, varbinds);

    std::vector<std::uint8_t> pdu_wrapped;
    pdu_wrapped.push_back(kTagGetRequest);
    append_length(pdu_wrapped, pdu.size());
    pdu_wrapped.insert(pdu_wrapped.end(), pdu.begin(), pdu.end());

    std::vector<std::uint8_t> message;
    append_integer(message, 0);
    append_octet_string(message, community_);
    append_sequence(message, pdu_wrapped);

    std::vector<std::uint8_t> packet;
    append_sequence(packet, message);
    return packet;
}

std::optional<SnmpValue> SnmpClient::decode_get_response(
    const std::vector<std::uint8_t>& packet) const {
    return extract_octet_string(packet);
}

std::optional<SnmpValue> SnmpClient::get(const std::string& oid) {
    if (!ensure_socket() || host_.empty()) {
        return std::nullopt;
    }

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* resolved = nullptr;
    const std::string port_text = std::to_string(port_);
    if (getaddrinfo(host_.c_str(), port_text.c_str(), &hints, &resolved) != 0) {
        return std::nullopt;
    }

    const auto request = encode_get_request(oid);
    ++request_id_;

#ifdef _WIN32
    const auto sock = static_cast<socket_t>(socket_);
    DWORD timeout = static_cast<DWORD>(timeout_ms_);
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
#else
    timeval timeout{};
    timeout.tv_sec = timeout_ms_ / 1000;
    timeout.tv_usec = (timeout_ms_ % 1000) * 1000;
    setsockopt(socket_, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
#endif

    std::optional<SnmpValue> result;
    for (int attempt = 0; attempt <= retries_ && !result; ++attempt) {
        for (auto ptr = resolved; ptr != nullptr && !result; ptr = ptr->ai_next) {
            const int sent = sendto(
#ifdef _WIN32
                sock,
#else
                socket_,
#endif
                reinterpret_cast<const char*>(request.data()),
                static_cast<int>(request.size()),
                0,
                ptr->ai_addr,
                static_cast<int>(ptr->ai_addrlen));
            if (sent < 0) {
                continue;
            }

            std::array<std::uint8_t, 65536> buffer{};
            const int received = recvfrom(
#ifdef _WIN32
                sock,
#else
                socket_,
#endif
                reinterpret_cast<char*>(buffer.data()),
                static_cast<int>(buffer.size()),
                0,
                nullptr,
                nullptr);
            if (received <= 0) {
                continue;
            }
            result = decode_get_response(
                std::vector<std::uint8_t>(buffer.begin(), buffer.begin() + received));
        }
    }

    freeaddrinfo(resolved);
    return result;
}

}  // namespace epson
