#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace epson {

std::vector<std::string> split(const std::string& text, char delimiter);
std::string trim(const std::string& text);
std::string to_upper_hex(std::uint8_t value);
std::optional<int> parse_int_auto(const std::string& text);
std::string wrap_text(const std::string& text, std::size_t width = 100);

// Derives candidate model names (e.g. "XP-205") from a printer's descriptive
// name (e.g. "EPSON XP-205 207 Series"), mirroring get_printer_models() in Python.
std::vector<std::string> get_printer_candidates(const std::string& input);

}  // namespace epson
