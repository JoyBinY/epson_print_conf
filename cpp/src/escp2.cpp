#include "epson_print_conf/escp2.hpp"

#include <array>
#include <ctime>
#include <stdexcept>

namespace epson {
namespace {

void append(Bytes& out, const Bytes& piece) {
    out.insert(out.end(), piece.begin(), piece.end());
}

void append(Bytes& out, std::initializer_list<std::uint8_t> piece) {
    out.insert(out.end(), piece.begin(), piece.end());
}

void append_str(Bytes& out, const std::string& text) {
    out.insert(out.end(), text.begin(), text.end());
}

int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    throw std::runtime_error("invalid hex digit");
}

}  // namespace

Bytes hex_to_bytes(const std::string& hex) {
    Bytes out;
    std::string cleaned;
    cleaned.reserve(hex.size());
    for (const char c : hex) {
        if (c != ' ' && c != '\n' && c != '\r' && c != '\t') {
            cleaned.push_back(c);
        }
    }
    if (cleaned.size() % 2 != 0) {
        throw std::runtime_error("hex string has odd length");
    }
    out.reserve(cleaned.size() / 2);
    for (std::size_t i = 0; i < cleaned.size(); i += 2) {
        out.push_back(static_cast<std::uint8_t>(
            (hex_digit(cleaned[i]) << 4) | hex_digit(cleaned[i + 1])));
    }
    return out;
}

Bytes EscP2::remote_cmd(const std::string& cmd, const Bytes& args) const {
    if (cmd.size() != 2) {
        throw std::runtime_error("command should be exactly 2 characters");
    }
    Bytes out;
    append_str(out, cmd);
    out.push_back(static_cast<std::uint8_t>(args.size() & 0xFF));
    out.push_back(static_cast<std::uint8_t>((args.size() >> 8) & 0xFF));
    append(out, args);
    return out;
}

EscP2::EscP2() {
    EXIT_PACKET_MODE = {0x00, 0x00, 0x00, 0x1B, 0x01};
    append_str(EXIT_PACKET_MODE, "@EJL 1284.4\n@EJL     \n");

    ENTER_D4 = {0x00, 0x00, 0x00, 0x1B, 0x01};
    append_str(ENTER_D4, "@EJL 1284.4\n@EJL\n@EJL\n");

    Bytes remote_args{0x00};
    append_str(remote_args, "REMOTE1");
    REMOTE_MODE = {0x1B};
    append(REMOTE_MODE, remote_cmd("(R", remote_args));

    ENTER_REMOTE_MODE = INITIALIZE_PRINTER;
    append(ENTER_REMOTE_MODE, INITIALIZE_PRINTER);
    append(ENTER_REMOTE_MODE, REMOTE_MODE);

    EXIT_REMOTE_MODE = {0x1B, 0x00, 0x00, 0x00};
    JOB_START = remote_cmd("JS", Bytes{0x00, 0x00, 0x00, 0x00});
    JOB_END = remote_cmd("JE", Bytes{0x00});
    PRINT_NOZZLE_CHECK = remote_cmd("NC", Bytes{0x00, 0x00});
    VERSION_INFORMATION = remote_cmd("VI", Bytes{0x00, 0x00});
    LD = remote_cmd("LD", Bytes{});
}

Bytes EscP2::set_timer() const {
    std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    const int year = local.tm_year + 1900;
    Bytes data{0x00};
    data.push_back(static_cast<std::uint8_t>((year >> 8) & 0xFF));
    data.push_back(static_cast<std::uint8_t>(year & 0xFF));
    data.push_back(static_cast<std::uint8_t>(local.tm_mon + 1));
    data.push_back(static_cast<std::uint8_t>(local.tm_mday));
    data.push_back(static_cast<std::uint8_t>(local.tm_hour));
    data.push_back(static_cast<std::uint8_t>(local.tm_min));
    data.push_back(static_cast<std::uint8_t>(local.tm_sec));
    return remote_cmd("TI", data);
}

Bytes EscP2::check_nozzles(int type) const {
    Bytes nozzle_check = PRINT_NOZZLE_CHECK;
    if (type == 1 && !nozzle_check.empty()) {
        nozzle_check.back() = 0x10;
    }
    Bytes out;
    append(out, EXIT_PACKET_MODE);
    append(out, ENTER_REMOTE_MODE);
    append(out, nozzle_check);
    append(out, EXIT_REMOTE_MODE);
    append(out, JOB_END);
    return out;
}

std::optional<Bytes> EscP2::clean_nozzles(int group_index, bool power_clean,
                                          int has_alt_mode) const {
    const bool alt = has_alt_mode >= 0;
    if (alt && (group_index > has_alt_mode || group_index < 0)) {
        return std::nullopt;
    }
    if (!alt && (group_index > 5 || group_index < 0)) {
        return std::nullopt;
    }

    int group = group_index;
    if (power_clean) {
        group |= 0x10;
    }

    if (alt && group_index == has_alt_mode) {
        Bytes out;
        append(out, INITIALIZE_PRINTER);
        if (power_clean) {
            append(out, hex_to_bytes("1B7C000600190784 7B420A"));
        } else {
            append(out, hex_to_bytes("1B7C000600190784 7B4202"));
        }
        return out;
    }

    Bytes out;
    append(out, EXIT_PACKET_MODE);
    append(out, ENTER_REMOTE_MODE);
    append(out, set_timer());
    append(out, remote_cmd("CH", Bytes{0x00, static_cast<std::uint8_t>(group)}));
    append(out, EXIT_REMOTE_MODE);
    append(out, ENTER_REMOTE_MODE);
    append(out, JOB_END);
    append(out, EXIT_REMOTE_MODE);
    return out;
}

Bytes EscP2::test_color_pattern(bool use_black23) const {
    const std::string TRI_BLACK = "1b6900010250008000";
    const std::string TRI_MAGENTA = "1b6901010250002a00";
    const std::string TRI_YELLOW = "1b6904010250002a00";
    const std::string TRI_CYAN = "1b6902010250002a00";
    const std::string TRI_BLACK2 = "1b6905010250002a00";
    const std::string TRI_BLACK3 = "1b6906010250002a00";

    const std::string SET_H_POS = "1b28240400";
    const std::string SET_V_POS = "1b28760400";
    const std::string USE_MONOCHROME = "1b284b02000001";
    const std::string USE_COLOR = "1b284b02000000";

    const std::array<std::string, 4> vsd_code = {"10", "11", "12", "13"};

    const std::string PATTERN_LARGE = "d9ff";
    const std::string PATTERN_MEDIUM = "d9aa";
    const std::string PATTERN_SMALL = "d955";
    const std::string PATTERN_NONE = "d900";
    const std::string PATTERN_NO_DOTS = PATTERN_NONE + PATTERN_NONE;

    const std::string PATTERN_LARGE_ALT = PATTERN_LARGE + PATTERN_NO_DOTS + PATTERN_LARGE;
    const std::string PATTERN_MEDIUM_ALT = PATTERN_MEDIUM + PATTERN_NO_DOTS + PATTERN_MEDIUM;
    const std::string PATTERN_SMALL_ALT = PATTERN_SMALL + PATTERN_NO_DOTS + PATTERN_SMALL;

    auto repeat = [](const std::string& s, int n) {
        std::string out;
        out.reserve(s.size() * n);
        for (int i = 0; i < n; ++i) {
            out += s;
        }
        return out;
    };

    struct Segment {
        Bytes label_sequence;
        int vsd;
        std::string alternating_pattern;
        std::string solid_pattern;
    };

    auto label = [&](const Bytes& prefix, const std::string& text) {
        Bytes out = prefix;
        append_str(out, text);
        return out;
    };

    std::vector<Segment> segments;
    {
        Bytes economy_prefix = EXIT_REMOTE_MODE;
        segments.push_back({label(economy_prefix, "\r\n\r\nEconomy\r\n"), 0,
                            PATTERN_LARGE_ALT, PATTERN_LARGE});
        segments.push_back({label(INITIALIZE_PRINTER, "\r\n\n\n\nVSD1 - Medium dot size - Normal\r\n"), 1,
                            PATTERN_MEDIUM_ALT, PATTERN_MEDIUM});
        segments.push_back({label(INITIALIZE_PRINTER, "\r\n\n\n\nVSD2 - Medium dot size - Fine\r\n"), 2,
                            PATTERN_MEDIUM_ALT, PATTERN_MEDIUM});
        segments.push_back({label(INITIALIZE_PRINTER, "\r\n\n\n\nVSD3 - Large dot size - Super Fine\r\n"), 3,
                            PATTERN_LARGE_ALT, PATTERN_LARGE});
        segments.push_back({label(INITIALIZE_PRINTER, "\r\n\n\n\nVSD3 - Medium dot size - Super Fine\r\n"), 3,
                            PATTERN_MEDIUM_ALT, PATTERN_MEDIUM});
        segments.push_back({label(INITIALIZE_PRINTER, "\r\n\n\n\nVSD3 - Small dot size - Super Fine\r\n"), 3,
                            PATTERN_SMALL_ALT, PATTERN_SMALL});
    }

    std::string parts;
    auto add_hex = [&](const std::string& hex) { parts += hex; };
    auto add_bytes_hex = [&](const Bytes& bytes) {
        static const char* digits = "0123456789abcdef";
        for (const auto b : bytes) {
            parts.push_back(digits[b >> 4]);
            parts.push_back(digits[b & 0x0F]);
        }
    };

    for (const auto& segment : segments) {
        add_bytes_hex(segment.label_sequence);
        add_hex(
            "1b2847010001"
            "1b28550500010101a005"
            "1b28430400c6410000"
            "1b28630800ffffffffc6410000"
            "1b28530800822e0000c6410000"
            "1b28440400" "68010301"
            "1b2865020000");
        add_hex(vsd_code[segment.vsd]);
        add_hex(
            "1b5502");
        add_hex(USE_MONOCHROME);
        add_hex(SET_V_POS + "00010000");

        // First block - black alternating
        add_hex(SET_H_POS + "00010000");
        add_hex(TRI_BLACK);
        add_hex(repeat(segment.alternating_pattern, 64));

        // Second block - Magenta/Yellow/Cyan alternating
        add_hex(USE_COLOR + SET_H_POS + "80060000");
        add_hex(TRI_MAGENTA);
        add_hex(repeat(segment.alternating_pattern, 21));
        add_hex(SET_H_POS + "80060000");
        add_hex(TRI_YELLOW);
        add_hex(repeat(segment.alternating_pattern, 21));
        add_hex(SET_H_POS + "80060000");
        add_hex(TRI_CYAN);
        add_hex(repeat(segment.alternating_pattern, 21));

        // Third block - Black solid
        add_hex(USE_MONOCHROME + SET_H_POS + "000c0000");
        add_hex(TRI_BLACK);
        add_hex(repeat(segment.solid_pattern, 256));

        // Fourth block - Magenta/Yellow/Cyan solid
        add_hex(USE_COLOR + SET_H_POS + "80110000");
        add_hex(TRI_MAGENTA);
        add_hex(repeat(segment.solid_pattern, 84));
        add_hex(SET_H_POS + "80110000");
        add_hex(TRI_YELLOW);
        add_hex(repeat(segment.solid_pattern, 84));
        add_hex(SET_H_POS + "80110000");
        add_hex(TRI_CYAN);
        add_hex(repeat(segment.solid_pattern, 84));

        // Fifth block - Black/Black2/Black3 solid
        if (use_black23) {
            add_hex(USE_COLOR + SET_H_POS + "00170000");
            add_hex(TRI_BLACK);
            add_hex(repeat(segment.solid_pattern, 84));
            add_hex(SET_H_POS + "00170000");
            add_hex(TRI_BLACK2);
            add_hex(repeat(segment.solid_pattern, 84));
            add_hex(SET_H_POS + "00170000");
            add_hex(TRI_BLACK3);
            add_hex(repeat(segment.solid_pattern, 84));
        }

        add_hex(SET_V_POS + "00030000");
    }

    {
        Bytes footer = INITIALIZE_PRINTER;
        append_str(footer, "\r\n\n\n\n");
        append_str(footer, "Epson Printer Configuration - Print Test Patterns");
        append_str(footer, "\r\n");
        add_bytes_hex(footer);
    }

    Bytes out;
    append(out, INITIALIZE_PRINTER);
    append(out, REMOTE_MODE);
    append(out, PRINT_NOZZLE_CHECK);
    append(out, hex_to_bytes(parts));
    append(out, INITIALIZE_PRINTER);
    out.push_back('\r');
    append(out, FF);
    append(out, INITIALIZE_PRINTER);
    append(out, REMOTE_MODE);
    append(out, LD);
    append(out, EXIT_REMOTE_MODE);
    append(out, INITIALIZE_PRINTER);
    append(out, REMOTE_MODE);
    append(out, LD);
    append(out, JOB_END);
    append(out, EXIT_REMOTE_MODE);
    return out;
}

}  // namespace epson
