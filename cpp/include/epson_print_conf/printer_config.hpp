#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace epson {

struct WasteConfig {
    std::vector<int> oids;
    double divider = 1.0;
};

struct PrinterParams {
    std::vector<int> read_key;
    std::string write_key;
    std::optional<WasteConfig> main_waste;
    std::optional<WasteConfig> borderless_waste;
    std::map<std::string, std::vector<int>> stats;
    std::map<int, int> raw_waste_reset;
    std::vector<int> serial_number;
    std::vector<std::vector<int>> serial_number_alternatives;
    std::vector<int> printer_head_id_h;
    std::vector<int> printer_head_id_f;
    std::vector<int> wifi_mac_address;
    std::vector<int> brand_name;
    std::vector<int> model_name;
    std::vector<int> last_printer_fatal_errors;
    nlohmann::json ink_replacement_counters;
};

class PrinterConfigDatabase {
public:
    static PrinterConfigDatabase load_from_file(const std::string& path);
    static PrinterConfigDatabase load_embedded_default();

    void merge(const PrinterConfigDatabase& other);
    void replace(const PrinterConfigDatabase& other);

    std::vector<std::string> valid_models() const;
    std::optional<PrinterParams> params_for(const std::string& model) const;
    const std::map<std::string, PrinterParams>& all() const { return printers_; }

private:
    static PrinterParams parse_params(const nlohmann::json& node);
    static std::vector<int> to_int_list(const nlohmann::json& node);
    static std::map<int, int> to_int_map(const nlohmann::json& node);

    std::map<std::string, PrinterParams> printers_;
};

}  // namespace epson
