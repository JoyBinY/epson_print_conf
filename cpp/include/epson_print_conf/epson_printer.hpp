#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "epson_print_conf/printer_config.hpp"
#include "epson_print_conf/snmp_client.hpp"

namespace epson {

class EpsonPrinter {
public:
    EpsonPrinter(
        const PrinterConfigDatabase& config_db,
        const std::string& model = {},
        const std::string& hostname = {},
        std::uint16_t port = 161,
        bool dry_run = false);

    bool has_model() const { return params_.has_value(); }
    const std::optional<PrinterParams>& params() const { return params_; }
    const PrinterConfigDatabase& config() const { return config_db_; }

    std::vector<std::string> valid_models() const;
    nlohmann::json stats() const;

    std::string epctrl_snmp_oid(const std::string& command, const std::vector<std::uint8_t>& payload) const;
    std::string epctrl_snmp_oid(const std::string& command, std::uint8_t payload) const;

    std::optional<std::vector<std::uint8_t>> fetch_oid_octets(const std::string& oid, const std::string& label = {});
    std::optional<std::string> read_eeprom(int address, const std::string& label = {});
    std::vector<std::optional<std::string>> read_eeprom_many(const std::vector<int>& addresses, const std::string& label = {});
    bool write_eeprom(int address, int value, const std::string& label = {});

    nlohmann::json get_snmp_info(const std::string& mib_name = {}) const;
    std::optional<std::string> get_serial_number() const;
    std::optional<std::string> get_wifi_mac_address() const;
    std::optional<nlohmann::json> get_stats(const std::string& stat_name = {}) const;
    std::optional<nlohmann::json> get_printer_status() const;
    std::optional<nlohmann::json> get_waste_ink_levels() const;
    std::optional<std::string> get_firmware_version() const;
    std::optional<std::string> get_printer_head_id() const;
    std::optional<std::vector<std::string>> get_last_printer_fatal_errors() const;

    bool reset_waste_ink_levels();
    bool temporary_reset_waste(int mode = 1);
    bool write_first_ti_received_time(int year, int month, int day);
    bool write_poweroff_timer(int minutes);
    bool write_wifi_mac_address(const std::string& mac);
    bool write_serial_number(const std::string& serial);

    std::optional<int> get_poweroff_timer() const;

    // Maintenance printing (LPR/ESC-P2). Return true on success, false on
    // communication failure, and std::nullopt when the printer has no hostname.
    std::optional<bool> print_check_nozzles(int type = 0) const;
    std::optional<bool> print_clean_nozzles(int group_index, bool power_clean = false,
                                            int has_alt_mode = -1) const;
    std::optional<bool> print_test_color_pattern(bool use_black23 = false) const;
    // Sends a raw payload to the printer over LPR (used for paper-feed tests).
    std::optional<bool> send_lpr_payload(const std::vector<std::uint8_t>& payload,
                                         const std::string& label = "Print tests") const;

    bool has_feature(const std::string& feature) const;
    const std::string& model() const { return model_; }
    const std::string& hostname() const { return hostname_; }

    std::vector<std::optional<int>> dump_eeprom(int start, int end);
    std::optional<std::vector<int>> brute_force_read_key(int minimum = 0, int maximum = 255);
    std::vector<std::string> list_known_keys() const;
    std::string write_sequence_to_string(const std::string& sequence) const;

    void set_timeout_ms(int timeout_ms);
    void set_retries(int retries);

private:
    static const std::map<std::string, std::string>& mib_info();

    std::string eeprom_oid_read_address(int oid) const;
    std::string eeprom_oid_write_address(int oid, int value) const;
    std::vector<int> caesar_list(const std::string& key) const;
    bool invalid_response(const std::vector<std::uint8_t>& response) const;
    std::optional<std::string> process_eeprom_response(const std::vector<std::uint8_t>& response, int oid, const std::string& label) const;

    PrinterConfigDatabase config_db_;
  mutable SnmpClient snmp_;
    std::optional<PrinterParams> params_;
    std::string model_;
    std::string hostname_;
    std::uint16_t port_;
    bool dry_run_;
};

}  // namespace epson
