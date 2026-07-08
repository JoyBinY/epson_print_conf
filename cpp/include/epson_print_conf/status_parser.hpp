#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace epson {

nlohmann::json parse_st2_status(const std::vector<std::uint8_t>& data);

}  // namespace epson
