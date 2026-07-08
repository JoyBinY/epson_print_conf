#include "epson_print_conf/util.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace epson {

std::vector<std::string> split(const std::string& text, char delimiter) {
    std::vector<std::string> parts;
    std::stringstream stream(text);
    std::string item;
    while (std::getline(stream, item, delimiter)) {
        parts.push_back(item);
    }
    return parts;
}

std::string trim(const std::string& text) {
    const auto begin = std::find_if_not(
        text.begin(), text.end(), [](unsigned char ch) { return std::isspace(ch); });
    const auto end = std::find_if_not(
        text.rbegin(), text.rend(), [](unsigned char ch) { return std::isspace(ch); }).base();
    if (begin >= end) {
        return {};
    }
    return std::string(begin, end);
}

std::string to_upper_hex(std::uint8_t value) {
    char buffer[3];
    std::snprintf(buffer, sizeof(buffer), "%02X", value);
    return buffer;
}

std::optional<int> parse_int_auto(const std::string& text) {
    try {
        std::size_t consumed = 0;
        int base = 10;
        std::string input = trim(text);
        if (input.size() > 2 && input[0] == '0' && (input[1] == 'x' || input[1] == 'X')) {
            base = 16;
        }
        const int value = std::stoi(input, &consumed, base);
        if (consumed != input.size()) {
            return std::nullopt;
        }
        return value;
    } catch (...) {
        return std::nullopt;
    }
}

std::vector<std::string> get_printer_candidates(const std::string& input) {
    std::vector<std::string> tokens;
    std::string current;
    for (const char ch : input) {
        if (ch == ' ' || ch == '/') {
            if (!current.empty()) {
                tokens.push_back(current);
                current.clear();
            }
        } else {
            current.push_back(ch);
        }
    }
    if (!current.empty()) {
        tokens.push_back(current);
    }

    auto has_digit = [](const std::string& s) {
        return std::any_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c); });
    };
    auto is_numeric = [](const std::string& s) {
        return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c); });
    };
    auto to_upper = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::toupper(c); });
        return s;
    };

    std::vector<std::string> processed;
    std::string non_numeric_part;
    std::string pre_model;
    for (const auto& token : tokens) {
        const std::string upper = to_upper(token);
        if (upper == "EPSON" || upper == "SERIES") {
            continue;
        }
        if (!has_digit(token)) {
            pre_model += token + " ";
            continue;
        }
        if (!is_numeric(token) && non_numeric_part.empty()) {
            for (const char c : token) {
                if (!std::isdigit(static_cast<unsigned char>(c))) {
                    non_numeric_part.push_back(c);
                }
            }
        }
        if (is_numeric(token)) {
            processed.push_back(pre_model + non_numeric_part + token);
        } else {
            processed.push_back(pre_model + token);
        }
    }
    if (processed.empty() && !pre_model.empty()) {
        processed.push_back(trim(pre_model));
    }
    return processed;
}

std::string wrap_text(const std::string& text, std::size_t width) {
    if (text.size() <= width) {
        return text;
    }
    std::string out;
    std::size_t pos = 0;
    while (pos < text.size()) {
        if (!out.empty()) {
            out += "\n  ";
        }
        out += text.substr(pos, width);
        pos += width;
    }
    return out;
}

}  // namespace epson
