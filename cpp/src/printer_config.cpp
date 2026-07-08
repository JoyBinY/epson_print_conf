#include "epson_print_conf/printer_config.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>

#ifndef EPSON_DEFAULT_CONFIG
#define EPSON_DEFAULT_CONFIG "data/printer_config.json"
#endif

namespace epson {

std::vector<int> PrinterConfigDatabase::to_int_list(const nlohmann::json& node) {
    std::vector<int> values;
    if (!node.is_array()) {
        return values;
    }
    for (const auto& item : node) {
        if (item.is_number_integer()) {
            values.push_back(item.get<int>());
        }
    }
    return values;
}

std::map<int, int> PrinterConfigDatabase::to_int_map(const nlohmann::json& node) {
    std::map<int, int> values;
    if (!node.is_object()) {
        return values;
    }
    for (auto it = node.begin(); it != node.end(); ++it) {
        values[std::stoi(it.key())] = it.value().get<int>();
    }
    return values;
}

PrinterParams PrinterConfigDatabase::parse_params(const nlohmann::json& node) {
    PrinterParams params;
    if (node.contains("read_key")) {
        params.read_key = to_int_list(node["read_key"]);
    }
    if (node.contains("write_key")) {
        params.write_key = node["write_key"].get<std::string>();
    }
    if (node.contains("main_waste")) {
        WasteConfig waste;
        waste.oids = to_int_list(node["main_waste"]["oids"]);
        waste.divider = node["main_waste"]["divider"].get<double>();
        params.main_waste = waste;
    }
    if (node.contains("borderless_waste")) {
        WasteConfig waste;
        waste.oids = to_int_list(node["borderless_waste"]["oids"]);
        waste.divider = node["borderless_waste"]["divider"].get<double>();
        params.borderless_waste = waste;
    }
    if (node.contains("stats") && node["stats"].is_object()) {
        for (auto it = node["stats"].begin(); it != node["stats"].end(); ++it) {
            params.stats[it.key()] = to_int_list(it.value());
        }
    }
    if (node.contains("raw_waste_reset")) {
        params.raw_waste_reset = to_int_map(node["raw_waste_reset"]);
    }
    if (node.contains("serial_number")) {
        const auto& serial = node["serial_number"];
        if (serial.is_array() && !serial.empty() && serial.front().is_array()) {
            for (const auto& group : serial) {
                params.serial_number_alternatives.push_back(to_int_list(group));
            }
        } else {
            params.serial_number = to_int_list(serial);
        }
    }
    if (node.contains("printer_head_id_h")) {
        params.printer_head_id_h = to_int_list(node["printer_head_id_h"]);
    }
    if (node.contains("printer_head_id_f")) {
        params.printer_head_id_f = to_int_list(node["printer_head_id_f"]);
    }
    if (node.contains("wifi_mac_address")) {
        params.wifi_mac_address = to_int_list(node["wifi_mac_address"]);
    }
    if (node.contains("brand_name")) {
        params.brand_name = to_int_list(node["brand_name"]);
    }
    if (node.contains("model_name")) {
        params.model_name = to_int_list(node["model_name"]);
    }
    if (node.contains("last_printer_fatal_errors")) {
        params.last_printer_fatal_errors = to_int_list(node["last_printer_fatal_errors"]);
    }
    if (node.contains("ink_replacement_counters")) {
        params.ink_replacement_counters = node["ink_replacement_counters"];
    }
    return params;
}

PrinterConfigDatabase PrinterConfigDatabase::load_from_file(const std::string& path) {
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("cannot open printer config: " + path);
    }
    nlohmann::json root;
    input >> root;
    PrinterConfigDatabase db;
    for (auto it = root.begin(); it != root.end(); ++it) {
        db.printers_[it.key()] = parse_params(it.value());
    }
    return db;
}

PrinterConfigDatabase PrinterConfigDatabase::load_embedded_default() {
    return load_from_file(EPSON_DEFAULT_CONFIG);
}

void PrinterConfigDatabase::merge(const PrinterConfigDatabase& other) {
    for (const auto& [name, params] : other.printers_) {
        printers_[name] = params;
    }
}

void PrinterConfigDatabase::replace(const PrinterConfigDatabase& other) {
    printers_ = other.printers_;
}

std::vector<std::string> PrinterConfigDatabase::valid_models() const {
    std::vector<std::string> models;
    for (const auto& [name, params] : printers_) {
        if (!params.read_key.empty()) {
            models.push_back(name);
        }
    }
    std::sort(models.begin(), models.end());
    return models;
}

std::optional<PrinterParams> PrinterConfigDatabase::params_for(const std::string& model) const {
    const auto it = printers_.find(model);
    if (it == printers_.end() || it->second.read_key.empty()) {
        return std::nullopt;
    }
    return it->second;
}

}  // namespace epson
