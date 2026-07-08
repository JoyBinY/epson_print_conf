#include "epson_print_conf/status_parser.hpp"

#include <algorithm>

namespace epson {
namespace {

const char* lookup(const std::map<int, const char*>& table, int key) {
    const auto it = table.find(key);
    return it == table.end() ? nullptr : it->second;
}

}  // namespace

nlohmann::json parse_st2_status(const std::vector<std::uint8_t>& data) {
    static const std::map<int, const char*> kStatusIds = {
        {0x00, "Error"}, {0x01, "Self Printing"}, {0x02, "Busy"}, {0x03, "Waiting"},
        {0x04, "Idle (ready to print)"}, {0x05, "Paused"}, {0x07, "Cleaning"},
        {0x08, "Factory shipment (not initialized)"}, {0x0a, "Shutdown"},
        {0x0f, "Nozzle Check"}, {0x11, "Charging"},
    };
    static const std::map<int, const char*> kErrIds = {
        {0x00, "Fatal error"}, {0x02, "Cover Open"}, {0x04, "Paper jam"},
        {0x05, "Ink out"}, {0x06, "Paper out"}, {0x10, "Ink overflow error (Waste ink pad counter overflow)"},
        {0x41, "Maintenance request"}, {0x4a, "Maintenance Box near End error"},
    };
    static const std::map<int, const char*> kColourIds = {
        {0x01, "Black"}, {0x03, "Cyan"}, {0x04, "Magenta"}, {0x05, "Yellow"},
        {0x06, "Light Cyan"}, {0x07, "Light Magenta"},
    };
    static const std::map<int, const char*> kInkColorIds = {
        {0x00, "Black"}, {0x01, "Cyan"}, {0x02, "Magenta"}, {0x03, "Yellow"},
        {0x04, "Light Cyan"}, {0x05, "Light Magenta"},
    };

    if (data.size() < 16) {
        return "invalid packet";
    }

    std::vector<std::uint8_t> buffer = data;
    const std::vector<std::uint8_t> expected = {
        0x00, 0x40, 0x42, 0x44, 0x43, 0x20, 0x53, 0x54, 0x32, 0x0D, 0x0A};
    if (!std::equal(expected.begin(), expected.end(), buffer.begin())) {
        const auto start = std::search(buffer.begin(), buffer.end(),
            std::begin(std::string("BDC ST2\r\n")), std::end(std::string("BDC ST2\r\n")));
        if (start == buffer.end()) {
            return "printer status error (must start with BDC ST2...)";
        }
        const auto offset = static_cast<std::size_t>(std::distance(buffer.begin(), start));
        buffer.insert(buffer.begin(), 2, 0x00);
        buffer.erase(buffer.begin() + 2, buffer.begin() + static_cast<long>(offset) + 2);
    }

    const std::uint16_t payload_len = static_cast<std::uint16_t>(buffer[11]) |
        (static_cast<std::uint16_t>(buffer[12]) << 8);
    if (buffer.size() - 13 != payload_len) {
        return "message error (invalid length)";
    }

    nlohmann::json result = nlohmann::json::object();
    std::size_t pos = 13;
    while (pos < buffer.size()) {
        if (pos + 2 > buffer.size()) {
            return "invalid element";
        }
        const std::uint8_t ftype = buffer[pos++];
        const std::uint8_t length = buffer[pos++];
        if (pos + length > buffer.size()) {
            return "invalid element length";
        }
        std::vector<std::uint8_t> item(buffer.begin() + static_cast<long>(pos),
                                         buffer.begin() + static_cast<long>(pos + length));
        pos += length;

        switch (ftype) {
        case 0x01: {
            const int code = item.empty() ? -1 : item[0];
            const char* text = lookup(kStatusIds, code);
            result["ready"] = (code == 3 || code == 4);
            if (text) {
                result["status"] = nlohmann::json::array({code, text});
            } else {
                result["status"] = nlohmann::json::array({code, "unknown: " + std::to_string(code)});
            }
            break;
        }
        case 0x02: {
            const int code = item.empty() ? -1 : item[0];
            const char* text = lookup(kErrIds, code);
            result["errcode"] = text ? text : ("unknown: " + std::to_string(code));
            break;
        }
        case 0x06:
            if (item == std::vector<std::uint8_t>{0x01, 0xff}) {
                result["paper_path"] = "Cut sheet (Rear)";
            } else {
                result["paper_path"] = item;
            }
            break;
        case 0x0f: {
            if (item.empty()) {
                break;
            }
            const int colour_len = item[0];
            nlohmann::json inks = nlohmann::json::array();
            for (int offset = 1; offset + 2 < static_cast<int>(item.size()); offset += colour_len) {
                const int colour = item[offset];
                const int ink_color = item[offset + 1];
                const int level = item[offset + 2];
                const char* name = lookup(kColourIds, colour);
                const char* ink_name = lookup(kInkColorIds, ink_color);
                inks.push_back(nlohmann::json::array({
                    colour, ink_color,
                    name ? name : ("0x" + std::to_string(colour)),
                    ink_name ? ink_name : ("0x" + std::to_string(ink_color)),
                    level}));
            }
            result["ink_level"] = inks;
            break;
        }
        case 0x10:
            result["loading_path"] = "fixed";
            break;
        case 0x13:
            if (item == std::vector<std::uint8_t>{0x01}) {
                result["cancel_code"] = "No request";
            } else {
                result["cancel_code"] = item;
            }
            break;
        case 0x19:
            if (item == std::vector<std::uint8_t>{0x00, 0x00, 0x00, 0x00, 0x00, 'u', 'n', 'k', 'n', 'o', 'w', 'n'}) {
                result["jobname"] = "Not defined";
            } else {
                result["jobname"] = item;
            }
            break;
        case 0x37: {
            if (item.empty()) {
                break;
            }
            const int num_bytes = item[0];
            int box = 1;
            for (int i = 1; i < static_cast<int>(item.size()); i += num_bytes) {
                const int state = item[i];
                std::string label;
                if (state == 0) {
                    label = "not full (" + std::to_string(state) + ")";
                } else if (state == 1) {
                    label = "near full (" + std::to_string(state) + ")";
                } else if (state == 2) {
                    label = "full (" + std::to_string(state) + ")";
                } else {
                    label = "unknown (" + std::to_string(state) + ")";
                }
                result["maintenance_box_" + std::to_string(box)] = label;
                if (num_bytes > 1 && i + 1 < static_cast<int>(item.size())) {
                    result["maintenance_box_reset_count_" + std::to_string(box)] = item[i + 1];
                }
                ++box;
            }
            break;
        }
        default: {
            if (!result.contains("unknown")) {
                result["unknown"] = nlohmann::json::array();
            }
            result["unknown"].push_back(nlohmann::json::array({
                "0x" + std::to_string(ftype), item}));
            break;
        }
        }
    }
    return result;
}

}  // namespace epson
