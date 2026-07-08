#include "epson_print_conf/epson_printer.hpp"

#include "epson_print_conf/escp2.hpp"
#include "epson_print_conf/lpr_client.hpp"
#include "epson_print_conf/status_parser.hpp"
#include "epson_print_conf/util.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cctype>
#include <iomanip>
#include <regex>
#include <sstream>

namespace epson {
namespace {

constexpr const char* kMibMgmt = "1.3.6.1.2";
constexpr const char* kPrintMib = "1.3.6.1.2.1.43";
constexpr const char* kMibEpson = "1.3.6.1.4.1.1248";
constexpr const char* kEpsonCtrlToOid = "1.3.6.1.4.1.1248.1.2.2.44.1.1.2.1";

std::string join_hex_reversed(const std::vector<std::optional<std::string>>& values) {
    std::string out;
    for (auto it = values.rbegin(); it != values.rend(); ++it) {
        if (!it->has_value()) {
            return {};
        }
        out += **it;
    }
    return out;
}

std::vector<std::uint8_t> sha1(const std::string& input) {
    // Minimal SHA-1 for temporary_reset_waste serial hash.
    std::uint32_t h0 = 0x67452301;
    std::uint32_t h1 = 0xEFCDAB89;
    std::uint32_t h2 = 0x98BADCFE;
    std::uint32_t h3 = 0x10325476;
    std::uint32_t h4 = 0xC3D2E1F0;

    std::vector<std::uint8_t> message(input.begin(), input.end());
    const std::uint64_t original_bit_len = message.size() * 8;
    message.push_back(0x80);
    while ((message.size() % 64) != 56) {
        message.push_back(0);
    }
    for (int i = 7; i >= 0; --i) {
        message.push_back(static_cast<std::uint8_t>((original_bit_len >> (i * 8)) & 0xFF));
    }

    auto rol = [](std::uint32_t value, int bits) {
        return (value << bits) | (value >> (32 - bits));
    };

    for (std::size_t chunk = 0; chunk < message.size(); chunk += 64) {
        std::uint32_t w[80]{};
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<std::uint32_t>(message[chunk + i * 4]) << 24) |
                   (static_cast<std::uint32_t>(message[chunk + i * 4 + 1]) << 16) |
                   (static_cast<std::uint32_t>(message[chunk + i * 4 + 2]) << 8) |
                   static_cast<std::uint32_t>(message[chunk + i * 4 + 3]);
        }
        for (int i = 16; i < 80; ++i) {
            w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }

        std::uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
        for (int i = 0; i < 80; ++i) {
            std::uint32_t f = 0, k = 0;
            if (i < 20) {
                f = (b & c) | ((~b) & d);
                k = 0x5A827999;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ED9EBA1;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8F1BBCDC;
            } else {
                f = b ^ c ^ d;
                k = 0xCA62C1D6;
            }
            const std::uint32_t temp = rol(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rol(b, 30);
            b = a;
            a = temp;
        }
        h0 += a;
        h1 += b;
        h2 += c;
        h3 += d;
        h4 += e;
    }

    std::vector<std::uint8_t> digest(20);
    const std::uint32_t hs[] = {h0, h1, h2, h3, h4};
    for (int i = 0; i < 5; ++i) {
        digest[i * 4] = static_cast<std::uint8_t>((hs[i] >> 24) & 0xFF);
        digest[i * 4 + 1] = static_cast<std::uint8_t>((hs[i] >> 16) & 0xFF);
        digest[i * 4 + 2] = static_cast<std::uint8_t>((hs[i] >> 8) & 0xFF);
        digest[i * 4 + 3] = static_cast<std::uint8_t>(hs[i] & 0xFF);
    }
    return digest;
}

}  // namespace

const std::map<std::string, std::string>& EpsonPrinter::mib_info() {
    static const std::map<std::string, std::string> info = {
        {"Model", std::string(kMibMgmt) + ".1.25.3.2.1.3.1"},
        {"Epson Printer Name", std::string(kMibEpson) + ".1.2.2.1.1.1.2.1"},
        {"Model short", std::string(kMibEpson) + ".1.1.3.1.3.8.0"},
        {"Descr", std::string(kMibMgmt) + ".1.1.1.0"},
        {"UpTime", std::string(kMibMgmt) + ".1.1.3.0"},
        {"Name", std::string(kMibMgmt) + ".1.1.5.0"},
        {"MAC Address", std::string(kMibMgmt) + ".1.2.2.1.6.1"},
        {"IP Address", std::string(kMibEpson) + ".1.1.3.1.4.19.1.3.1"},
        {"WiFi", std::string(kMibEpson) + ".1.1.3.1.29.2.1.9.0"},
        {"MAC Addr", std::string(kMibEpson) + ".1.1.3.1.1.5.0"},
        {"device_id", "1.3.6.1.4.1.11.2.3.9.1.1.7.0"},
        {"Lang 5", std::string(kPrintMib) + ".15.1.1.3.1.5"},
        {"Total printed pages", std::string(kPrintMib) + ".10.2.1.4.1.1"},
        {"Power Off Timer", std::string(kEpsonCtrlToOid) + ".111.116.2.0.1.1"},
    };
    return info;
}

EpsonPrinter::EpsonPrinter(
    const PrinterConfigDatabase& config_db,
    const std::string& model,
    const std::string& hostname,
    std::uint16_t port,
    bool dry_run)
    : config_db_(config_db),
      model_(model),
      hostname_(hostname),
      port_(port),
      dry_run_(dry_run) {
    snmp_.set_target(hostname_, port_);
    if (!model_.empty()) {
        params_ = config_db_.params_for(model_);
    }
}

void EpsonPrinter::set_timeout_ms(int timeout_ms) { snmp_.set_timeout_ms(timeout_ms); }
void EpsonPrinter::set_retries(int retries) { snmp_.set_retries(retries); }

std::vector<std::string> EpsonPrinter::valid_models() const {
    return config_db_.valid_models();
}

std::vector<int> EpsonPrinter::caesar_list(const std::string& key) const {
    std::vector<int> out;
    out.reserve(key.size());
    for (const unsigned char ch : key) {
        out.push_back(ch == 0 ? 0 : static_cast<int>(ch) + 1);
    }
    return out;
}

std::string EpsonPrinter::epctrl_snmp_oid(const std::string& command, std::uint8_t payload) const {
    return epctrl_snmp_oid(command, std::vector<std::uint8_t>{payload});
}

std::string EpsonPrinter::epctrl_snmp_oid(
    const std::string& command,
    const std::vector<std::uint8_t>& payload) const {
    std::ostringstream oid;
    oid << kEpsonCtrlToOid << '.';
    oid << static_cast<int>(command[0]) << '.' << static_cast<int>(command[1]) << '.';
    oid << static_cast<int>(payload.size() & 0xFF) << '.'
        << static_cast<int>((payload.size() >> 8) & 0xFF);
    for (const auto byte : payload) {
        oid << '.' << static_cast<int>(byte);
    }
    return oid.str();
}

std::optional<std::vector<std::uint8_t>> EpsonPrinter::fetch_oid_octets(
    const std::string& oid,
    const std::string& /*label*/) {
    if (hostname_.empty()) {
        return std::nullopt;
    }
    const auto value = snmp_.get(oid);
    if (!value) {
        return std::nullopt;
    }
    if (!value->octets.empty()) {
        return value->octets;
    }
    return std::vector<std::uint8_t>(value->printable.begin(), value->printable.end());
}

bool EpsonPrinter::invalid_response(const std::vector<std::uint8_t>& response) const {
    if (response.empty()) {
        return true;
    }
    return response.size() < 2 || response[0] != 0 || response.back() != 12;
}

std::string EpsonPrinter::eeprom_oid_read_address(int oid) const {
    if (!params_ || params_->read_key.size() < 2) {
        return {};
    }
    int msb = 0;
    int lsb = oid;
    if (oid > 255) {
        msb = oid / 256;
        lsb = oid % 256;
    }
    return epctrl_snmp_oid("||", {
        static_cast<std::uint8_t>(params_->read_key[0]),
        static_cast<std::uint8_t>(params_->read_key[1]),
        'A',
        static_cast<std::uint8_t>(~'A' & 0xFF),
        static_cast<std::uint8_t>((('A' >> 1) & 0x7F) | (('A' << 7) & 0x80)),
        static_cast<std::uint8_t>(lsb),
        static_cast<std::uint8_t>(msb),
    });
}

std::string EpsonPrinter::eeprom_oid_write_address(int oid, int value) const {
    if (!params_ || params_->read_key.size() < 2 || params_->write_key.empty()) {
        return {};
    }
    int msb = 0;
    int lsb = oid;
    if (oid > 255) {
        msb = oid / 256;
        lsb = oid % 256;
    }
    std::vector<std::uint8_t> payload = {
        static_cast<std::uint8_t>(params_->read_key[0]),
        static_cast<std::uint8_t>(params_->read_key[1]),
        'B',
        static_cast<std::uint8_t>(~'B' & 0xFF),
        static_cast<std::uint8_t>((('B' >> 1) & 0x7F) | (('B' << 7) & 0x80)),
        static_cast<std::uint8_t>(lsb),
        static_cast<std::uint8_t>(msb),
        static_cast<std::uint8_t>(value & 0xFF),
    };
    const auto encoded = caesar_list(params_->write_key);
    payload.insert(payload.end(), encoded.begin(), encoded.end());
    return epctrl_snmp_oid("||", payload);
}

std::optional<std::string> EpsonPrinter::process_eeprom_response(
    const std::vector<std::uint8_t>& response,
    int oid,
    const std::string& /*label*/) const {
    if (invalid_response(response)) {
        return std::nullopt;
    }
    const std::string text(response.begin(), response.end());
    static const std::regex pattern(R"(EE:([0-9A-Fa-f]{6}))");
    std::smatch match;
    if (!std::regex_search(text, match, pattern)) {
        return std::nullopt;
    }
    const std::string payload = match[1].str();
    const int addr = std::stoi(payload.substr(0, 4), nullptr, 16);
    if (addr != oid) {
        return std::nullopt;
    }
    std::string value = payload.substr(4);
    std::transform(value.begin(), value.end(), value.begin(), ::toupper);
    return value;
}

std::optional<std::string> EpsonPrinter::read_eeprom(int address, const std::string& label) {
    const auto oid = eeprom_oid_read_address(address);
    const auto response = fetch_oid_octets(oid, label);
    if (!response) {
        return std::nullopt;
    }
    return process_eeprom_response(*response, address, label);
}

std::vector<std::optional<std::string>> EpsonPrinter::read_eeprom_many(
    const std::vector<int>& addresses,
    const std::string& label) {
    std::vector<std::optional<std::string>> results;
    results.reserve(addresses.size());
    for (const int address : addresses) {
        results.push_back(read_eeprom(address, label));
    }
    if (std::any_of(results.begin(), results.end(), [](const auto& value) { return !value; })) {
        return std::vector<std::optional<std::string>>(addresses.size(), std::nullopt);
    }
    return results;
}

bool EpsonPrinter::write_eeprom(int address, int value, const std::string& label) {
    if (!params_ || params_->write_key.empty()) {
        return false;
    }
    const auto oid = dry_run_ ? eeprom_oid_read_address(address) : eeprom_oid_write_address(address, value);
    const auto response = fetch_oid_octets(oid, label);
    if (!response) {
        return false;
    }
    const std::string text(response->begin(), response->end());
    if (!dry_run_ && text.find(":OK;") == std::string::npos) {
        return false;
    }
    return !invalid_response(*response);
}

nlohmann::json EpsonPrinter::get_snmp_info(const std::string& mib_name) const {
    nlohmann::json result = nlohmann::json::object();
    const auto& info = mib_info();
    if (!mib_name.empty()) {
        const auto it = info.find(mib_name);
        if (it == info.end()) {
            return result;
        }
        const auto response = const_cast<EpsonPrinter*>(this)->fetch_oid_octets(it->second, "get_snmp_info");
        if (response) {
            result[mib_name] = std::string(response->begin(), response->end());
        }
        return result;
    }
    for (const auto& [name, oid] : info) {
        const auto response = const_cast<EpsonPrinter*>(this)->fetch_oid_octets(oid, "get_snmp_info");
        if (response) {
            result[name] = std::string(response->begin(), response->end());
        }
    }
    return result;
}

std::optional<std::string> EpsonPrinter::get_serial_number() const {
    if (!params_) {
        return std::nullopt;
    }

    auto decode_group = [&](const std::vector<int>& group) -> std::optional<std::string> {
        const auto values = const_cast<EpsonPrinter*>(this)->read_eeprom_many(group, "serial_number");
        std::string serial;
        for (const auto& value : values) {
            if (!value) {
                return std::nullopt;
            }
            const int byte = value->empty() ? 0x3f : std::stoi(*value, nullptr, 16);
            serial.push_back(static_cast<char>(byte));
        }
        return serial;
    };

    if (!params_->serial_number_alternatives.empty()) {
        std::optional<std::string> previous;
        for (const auto& group : params_->serial_number_alternatives) {
            const auto decoded = decode_group(group);
            if (!decoded) {
                return std::nullopt;
            }
            if (previous && *previous != *decoded) {
                return std::nullopt;
            }
            previous = decoded;
        }
        return previous;
    }

    if (params_->serial_number.empty()) {
        return std::nullopt;
    }
    return decode_group(params_->serial_number);
}

std::optional<std::string> EpsonPrinter::get_wifi_mac_address() const {
    if (!params_ || params_->wifi_mac_address.empty()) {
        return std::nullopt;
    }
    const auto values = const_cast<EpsonPrinter*>(this)->read_eeprom_many(
        params_->wifi_mac_address, "get_wifi_mac_address");
    std::string mac;
    for (const auto& value : values) {
        if (!value) {
            return std::nullopt;
        }
        if (!mac.empty()) {
            mac += "-";
        }
        std::string octet = *value;
        std::transform(octet.begin(), octet.end(), octet.begin(), ::toupper);
        mac += octet;
    }
    return mac;
}

std::optional<int> EpsonPrinter::get_poweroff_timer() const {
    const auto stats = get_stats("Power off timer");
    if (!stats || !stats->contains("Power off timer") ||
        (*stats)["Power off timer"].is_null()) {
        return std::nullopt;
    }
    return (*stats)["Power off timer"].get<int>();
}

bool EpsonPrinter::has_feature(const std::string& feature) const {
    if (!params_) {
        return false;
    }
    if (feature == "wifi_mac_address") {
        return !params_->wifi_mac_address.empty();
    }
    if (feature == "serial_number") {
        return !params_->serial_number.empty() ||
               !params_->serial_number_alternatives.empty();
    }
    if (feature == "read_key") {
        return !params_->read_key.empty();
    }
    if (feature == "write_key") {
        return !params_->write_key.empty();
    }
    if (feature == "Power off timer") {
        return params_->stats.count("Power off timer") > 0;
    }
    if (feature == "First TI received time") {
        return params_->stats.count("First TI received time") > 0;
    }
    if (feature == "reset_waste") {
        return !params_->raw_waste_reset.empty() || params_->main_waste.has_value();
    }
    return false;
}

bool EpsonPrinter::write_wifi_mac_address(const std::string& mac) {
    if (!params_ || params_->wifi_mac_address.empty()) {
        return false;
    }
    std::vector<int> octets;
    std::string token;
    for (char ch : mac) {
        if (ch == '-' || ch == ':') {
            if (!token.empty()) {
                octets.push_back(std::stoi(token, nullptr, 16));
                token.clear();
            }
        } else {
            token.push_back(ch);
            if (token.size() == 2 && mac.find('-') == std::string::npos &&
                mac.find(':') == std::string::npos) {
                octets.push_back(std::stoi(token, nullptr, 16));
                token.clear();
            }
        }
    }
    if (!token.empty()) {
        octets.push_back(std::stoi(token, nullptr, 16));
    }
    if (octets.size() != params_->wifi_mac_address.size()) {
        return false;
    }
    for (std::size_t i = 0; i < octets.size(); ++i) {
        if (!write_eeprom(params_->wifi_mac_address[i], octets[i], "update_wifi_mac_address")) {
            return false;
        }
    }
    return true;
}

bool EpsonPrinter::write_serial_number(const std::string& serial) {
    if (!params_) {
        return false;
    }
    std::vector<int> codes;
    codes.reserve(serial.size());
    for (unsigned char ch : serial) {
        codes.push_back(static_cast<int>(ch));
    }

    auto write_group = [&](const std::vector<int>& oids) -> bool {
        if (oids.size() != codes.size()) {
            return false;
        }
        for (std::size_t i = 0; i < oids.size(); ++i) {
            if (!write_eeprom(oids[i], codes[i], "update_serial_number")) {
                return false;
            }
        }
        return true;
    };

    if (!params_->serial_number_alternatives.empty()) {
        for (const auto& group : params_->serial_number_alternatives) {
            if (!write_group(group)) {
                return false;
            }
        }
        return true;
    }
    if (params_->serial_number.empty()) {
        return false;
    }
    return write_group(params_->serial_number);
}

std::optional<nlohmann::json> EpsonPrinter::get_stats(const std::string& stat_name) const {
    if (!params_ || params_->stats.empty()) {
        return std::nullopt;
    }
    nlohmann::json result = nlohmann::json::object();
    const auto& stats = params_->stats;
    auto process = [&](const std::string& name, const std::vector<int>& oids) {
        int total = 0;
        for (const int oid : oids) {
            const auto value = const_cast<EpsonPrinter*>(this)->read_eeprom(oid, name);
            if (!value) {
                result[name] = nullptr;
                return;
            }
            total = (total << 8) + std::stoi(*value, nullptr, 16);
        }
        if (name == "MAC Address") {
            std::ostringstream mac;
            for (int i = 5; i >= 0; --i) {
                if (i != 5) {
                    mac << '-';
                }
                mac << std::uppercase << std::hex << std::setw(2) << std::setfill('0')
                    << ((total >> (i * 8)) & 0xFF);
            }
            result[name] = mac.str();
        } else {
            result[name] = total;
        }
    };

    if (!stat_name.empty()) {
        const auto it = stats.find(stat_name);
        if (it == stats.end()) {
            return result;
        }
        process(stat_name, it->second);
        return result;
    }

    for (const auto& [name, oids] : stats) {
        process(name, oids);
    }

    if (result.contains("First TI received time") && !result["First TI received time"].is_null()) {
        const int ftrt = result["First TI received time"];
        const int year = 2000 + ftrt / (16 * 32);
        const int month = (ftrt - (year - 2000) * (16 * 32)) / 32;
        const int day = ftrt - (year - 2000) * 16 * 32 - 32 * month;
        std::ostringstream formatted;
        const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        if (month >= 1 && month <= 12) {
            formatted << std::setw(2) << std::setfill('0') << day << ' '
                      << months[month - 1] << ' ' << year;
            result["First TI received time"] = formatted.str();
        }
    }
    return result;
}

std::optional<nlohmann::json> EpsonPrinter::get_printer_status() const {
    const auto oid = epctrl_snmp_oid("st", std::vector<std::uint8_t>{1, 0, 1});
    const auto response = const_cast<EpsonPrinter*>(this)->fetch_oid_octets(oid, "get_printer_status");
    if (!response) {
        return std::nullopt;
    }
    return parse_st2_status(*response);
}

std::optional<nlohmann::json> EpsonPrinter::get_waste_ink_levels() const {
    if (!params_ || !params_->main_waste) {
        return std::nullopt;
    }
    nlohmann::json result = nlohmann::json::object();
    const auto process = [&](const char* key, const WasteConfig& waste) -> bool {
        const auto values = const_cast<EpsonPrinter*>(this)->read_eeprom_many(waste.oids, key);
        const auto hex = join_hex_reversed(values);
        if (hex.empty()) {
            return false;
        }
        const int level = std::stoi(hex, nullptr, 16);
        result[key] = std::round((level / waste.divider) * 100.0) / 100.0;
        return true;
    };
    if (!process("main_waste", *params_->main_waste)) {
        return std::nullopt;
    }
    if (params_->borderless_waste) {
        process("borderless_waste", *params_->borderless_waste);
    }
    return result;
}

std::optional<std::string> EpsonPrinter::get_firmware_version() const {
    const auto oid = epctrl_snmp_oid("vi", static_cast<std::uint8_t>(0));
    const auto response = const_cast<EpsonPrinter*>(this)->fetch_oid_octets(oid, "get_firmware_version");
    if (!response || invalid_response(*response)) {
        return std::nullopt;
    }
    const std::string text(response->begin(), response->end());
    const auto marker = text.find("@BDC PS\r\nvi:");
    if (marker == std::string::npos) {
        return std::nullopt;
    }
    const auto end = text.find(';', marker);
    if (end == std::string::npos) {
        return std::nullopt;
    }
    return text.substr(marker + 12, end - marker - 12);
}

std::optional<std::string> EpsonPrinter::get_printer_head_id() const {
    if (!params_ || params_->printer_head_id_h.empty() || params_->printer_head_id_f.empty()) {
        return std::nullopt;
    }
    const auto a = const_cast<EpsonPrinter*>(this)->read_eeprom_many(params_->printer_head_id_h, "printer_head_id_h");
    const auto b = const_cast<EpsonPrinter*>(this)->read_eeprom_many(params_->printer_head_id_f, "printer_head_id_f");
    if (std::any_of(a.begin(), a.end(), [](const auto& v) { return !v; }) ||
        std::any_of(b.begin(), b.end(), [](const auto& v) { return !v; })) {
        return std::nullopt;
    }
    std::ostringstream out;
    for (const auto& value : a) {
        out << *value;
    }
    out << " - ";
    for (const auto& value : b) {
        out << *value;
    }
    return out.str();
}

std::optional<std::vector<std::string>> EpsonPrinter::get_last_printer_fatal_errors() const {
    if (!params_ || params_->last_printer_fatal_errors.empty()) {
        return std::nullopt;
    }
    const auto values = const_cast<EpsonPrinter*>(this)->read_eeprom_many(
        params_->last_printer_fatal_errors, "last_printer_fatal_errors");
    std::vector<std::string> out;
    for (const auto& value : values) {
        if (!value) {
            return std::nullopt;
        }
        out.push_back(*value);
    }
    return out;
}

nlohmann::json EpsonPrinter::stats() const {
    nlohmann::json result = nlohmann::json::object();
    if (const auto value = get_snmp_info()) {
        result["snmp_info"] = value;
    }
    if (const auto value = get_serial_number()) {
        result["serial_number"] = *value;
    }
    if (const auto value = get_firmware_version()) {
        result["firmware_version"] = *value;
    }
    if (const auto value = get_printer_head_id()) {
        result["printer_head_id"] = *value;
    }
    if (const auto value = get_printer_status()) {
        result["printer_status"] = *value;
    }
    if (const auto value = get_waste_ink_levels()) {
        result["waste_ink_levels"] = *value;
    }
    if (const auto value = get_stats()) {
        result["stats"] = *value;
    }
    if (const auto value = get_last_printer_fatal_errors()) {
        result["last_printer_fatal_errors"] = *value;
    }
    return result;
}

bool EpsonPrinter::reset_waste_ink_levels() {
    if (!params_) {
        return false;
    }
    if (!params_->raw_waste_reset.empty()) {
        for (const auto& [oid, value] : params_->raw_waste_reset) {
            if (!write_eeprom(oid, value, "raw_waste_reset")) {
                return false;
            }
        }
        return true;
    }
    if (!params_->main_waste) {
        return false;
    }
    for (const int oid : params_->main_waste->oids) {
        if (!write_eeprom(oid, 0, "main_waste")) {
            return false;
        }
    }
    if (params_->borderless_waste) {
        for (const int oid : params_->borderless_waste->oids) {
            if (!write_eeprom(oid, 0, "borderless_waste")) {
                return false;
            }
        }
    }
    return true;
}

bool EpsonPrinter::temporary_reset_waste(int mode) {
    const auto serial = get_serial_number();
    if (!serial) {
        return false;
    }
    const auto digest = sha1(*serial);
    std::vector<std::uint8_t> payload{
        static_cast<std::uint8_t>(mode & 0xFF),
        static_cast<std::uint8_t>((mode >> 8) & 0xFF),
    };
    payload.insert(payload.end(), digest.begin(), digest.end());
    const auto oid = epctrl_snmp_oid("rw", payload);
    const auto response = fetch_oid_octets(oid, "temp_reset_waste");
    if (!response) {
        return false;
    }
    const std::string text(response->begin(), response->end());
    return text.find("rw:01:OK;") != std::string::npos;
}

bool EpsonPrinter::write_first_ti_received_time(int year, int month, int day) {
    if (!params_) {
        return false;
    }
    const auto it = params_->stats.find("First TI received time");
    if (it == params_->stats.end() || it->second.size() < 2) {
        return false;
    }
    const int encoded = (year - 2000) * 16 * 32 + 32 * month + day;
    return write_eeprom(it->second[0], encoded / 256, "First TI received time") &&
           write_eeprom(it->second[1], encoded % 256, "First TI received time");
}

bool EpsonPrinter::write_poweroff_timer(int minutes) {
    if (!params_) {
        return false;
    }
    const auto it = params_->stats.find("Power off timer");
    if (it == params_->stats.end() || it->second.size() < 2) {
        return false;
    }
    return write_eeprom(it->second[0], minutes / 256, "Write power off timer") &&
           write_eeprom(it->second[1], minutes % 256, "Write power off timer");
}

std::vector<std::optional<int>> EpsonPrinter::dump_eeprom(int start, int end) {
    std::vector<std::optional<int>> values;
    for (int address = start; address <= end; ++address) {
        const auto value = read_eeprom(address, "dump_eeprom");
        if (!value) {
            values.push_back(std::nullopt);
        } else {
            values.push_back(std::stoi(*value, nullptr, 16));
        }
    }
    return values;
}

std::optional<std::vector<int>> EpsonPrinter::brute_force_read_key(int minimum, int maximum) {
    if (!params_) {
        return std::nullopt;
    }
    PrinterParams trial = *params_;
    for (int x = minimum; x <= maximum; ++x) {
        for (int y = minimum; y <= maximum; ++y) {
            if (x == y) {
                continue;
            }
            trial.read_key = {x, y};
            params_ = trial;
            if (read_eeprom(0x00, "brute_force_read_key")) {
                return std::vector<int>{x, y};
            }
        }
    }
    return std::nullopt;
}

std::vector<std::string> EpsonPrinter::list_known_keys() const {
    std::vector<std::string> lines;
    for (const auto& [model, params] : config_db_.all()) {
        if (params.read_key.empty()) {
            continue;
        }
        std::ostringstream line;
        line << std::setw(25) << model << ": ["
             << params.read_key[0] << ", " << params.read_key[1] << "]";
        if (!params.write_key.empty()) {
            line << " - " << params.write_key;
        } else {
            line << " (unknown write key)";
        }
        lines.push_back(line.str());
    }
    return lines;
}

std::string EpsonPrinter::write_sequence_to_string(const std::string& sequence) const {
    std::string decoded;
    for (const auto& part : split(sequence, '.')) {
        const auto value = parse_int_auto(trim(part));
        if (!value) {
            return {};
        }
        decoded.push_back(static_cast<char>(*value - 1));
    }
    return decoded;
}

std::optional<bool> EpsonPrinter::send_lpr_payload(
    const std::vector<std::uint8_t>& payload, const std::string& label) const {
    if (hostname_.empty()) {
        return std::nullopt;
    }
    try {
        LprClient lpr(hostname_, "LPR", 240.0, "PASSTHRU", label);
        lpr.connect();
        lpr.send(payload);
        lpr.disconnect();
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

std::optional<bool> EpsonPrinter::print_check_nozzles(int type) const {
    if (hostname_.empty()) {
        return std::nullopt;
    }
    EscP2 escp2;
    return send_lpr_payload(escp2.check_nozzles(type), "Check nozzles");
}

std::optional<bool> EpsonPrinter::print_clean_nozzles(int group_index,
                                                      bool power_clean,
                                                      int has_alt_mode) const {
    EscP2 escp2;
    const auto pattern = escp2.clean_nozzles(group_index, power_clean, has_alt_mode);
    if (hostname_.empty()) {
        return std::nullopt;
    }
    if (!pattern) {
        return std::nullopt;
    }
    return send_lpr_payload(*pattern, "Clean nozzles");
}

std::optional<bool> EpsonPrinter::print_test_color_pattern(bool use_black23) const {
    if (hostname_.empty()) {
        return std::nullopt;
    }
    EscP2 escp2;
    return send_lpr_payload(escp2.test_color_pattern(use_black23), "Color test pattern");
}

}  // namespace epson
