#include "epson_print_conf/epson_printer.hpp"
#include "epson_print_conf/printer_config.hpp"
#include "epson_print_conf/util.hpp"

#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

struct Options {
    std::string model;
    std::string hostname;
    std::uint16_t port = 161;
    std::string config_path;
    bool override_config = false;
    bool info = false;
    bool debug = false;
    bool dry_run = false;
    bool reset_waste_ink = false;
    bool temp_reset_waste = false;
    bool detect_key = false;
    std::string query;
    std::string read_eeprom;
    std::string write_eeprom;
    int dump_start = -1;
    int dump_end = -1;
    int ftrt_year = -1;
    int ftrt_month = -1;
    int ftrt_day = -1;
    int poweroff_minutes = -1;
    std::string ws_to_string;
    int timeout_ms = 2000;
    int retries = 1;
};

void print_usage() {
    std::cout <<
        "Usage: epson_print_conf -m MODEL -a HOSTNAME [options]\n\n"
        "Options:\n"
        "  -m, --model MODEL              Printer model (use ? to list models)\n"
        "  -a, --address HOSTNAME         Printer IP or hostname\n"
        "  -p, --port PORT                SNMP port (default 161)\n"
        "  -i, --info                     Print all printer information\n"
        "  -q, --query QUERY              Print specific information\n"
        "  --reset_waste_ink              Reset waste ink levels\n"
        "  --temp_reset_waste_ink         Temporary reset waste ink levels\n"
        "  --detect-key                   Detect read_key via brute force\n"
        "  -R, --read-eeprom ADDRS        Read EEPROM addresses (comma-separated)\n"
        "  -W, --write-eeprom PAIRS       Write EEPROM (addr:value,...)\n"
        "  -e START END                   Dump EEPROM range\n"
        "  --write-first-ti-received-time Y M D\n"
        "  --write-poweroff-timer MINUTES\n"
        "  -S, --write-sequence-to-string SEQ\n"
        "  -P, --config PATH              Printer config JSON path\n"
        "  -O, --override                 Replace default config with -P file\n"
        "  --dry-run                      Dry-run write operations\n"
        "  -t, --timeout SECONDS          SNMP timeout\n"
        "  -r, --retries N                SNMP retries\n"
        "  -d, --debug                    Verbose output\n"
        "  -h, --help                     Show help\n";
}

bool parse_args(int argc, char** argv, Options& opts) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto need_value = [&](const char* name) -> std::string {
            if (i + 1 >= argc) {
                throw std::runtime_error(std::string("missing value for ") + name);
            }
            return argv[++i];
        };

        if (arg == "-h" || arg == "--help") {
            print_usage();
            return false;
        } else if (arg == "-m" || arg == "--model") {
            opts.model = need_value(arg.c_str());
        } else if (arg == "-a" || arg == "--address") {
            opts.hostname = need_value(arg.c_str());
        } else if (arg == "-p" || arg == "--port") {
            const auto port = epson::parse_int_auto(need_value(arg.c_str()));
            if (!port) {
                throw std::runtime_error("invalid port");
            }
            opts.port = static_cast<std::uint16_t>(*port);
        } else if (arg == "-i" || arg == "--info") {
            opts.info = true;
        } else if (arg == "-q" || arg == "--query") {
            opts.query = need_value(arg.c_str());
        } else if (arg == "--reset_waste_ink") {
            opts.reset_waste_ink = true;
        } else if (arg == "--temp_reset_waste_ink") {
            opts.temp_reset_waste = true;
        } else if (arg == "--detect-key") {
            opts.detect_key = true;
        } else if (arg == "-R" || arg == "--read-eeprom") {
            opts.read_eeprom = need_value(arg.c_str());
        } else if (arg == "-W" || arg == "--write-eeprom") {
            opts.write_eeprom = need_value(arg.c_str());
        } else if (arg == "-e" || arg == "--eeprom-dump") {
            const auto start = epson::parse_int_auto(need_value(arg.c_str()));
            const auto end = epson::parse_int_auto(need_value(arg.c_str()));
            if (!start || !end) {
                throw std::runtime_error("invalid eeprom dump range");
            }
            opts.dump_start = *start;
            opts.dump_end = *end;
        } else if (arg == "--write-first-ti-received-time") {
            const auto year = epson::parse_int_auto(need_value(arg.c_str()));
            const auto month = epson::parse_int_auto(need_value(arg.c_str()));
            const auto day = epson::parse_int_auto(need_value(arg.c_str()));
            if (!year || !month || !day) {
                throw std::runtime_error("invalid first TI date");
            }
            opts.ftrt_year = *year;
            opts.ftrt_month = *month;
            opts.ftrt_day = *day;
        } else if (arg == "--write-poweroff-timer") {
            const auto minutes = epson::parse_int_auto(need_value(arg.c_str()));
            if (!minutes) {
                throw std::runtime_error("invalid poweroff timer");
            }
            opts.poweroff_minutes = *minutes;
        } else if (arg == "-S" || arg == "--write-sequence-to-string") {
            opts.ws_to_string = need_value(arg.c_str());
        } else if (arg == "-P" || arg == "--config") {
            opts.config_path = need_value(arg.c_str());
        } else if (arg == "-O" || arg == "--override") {
            opts.override_config = true;
        } else if (arg == "--dry-run") {
            opts.dry_run = true;
        } else if (arg == "-t" || arg == "--timeout") {
            const auto seconds = std::stod(need_value(arg.c_str()));
            opts.timeout_ms = static_cast<int>(seconds * 1000.0);
        } else if (arg == "-r" || arg == "--retries") {
            opts.retries = std::stoi(need_value(arg.c_str()));
        } else if (arg == "-d" || arg == "--debug") {
            opts.debug = true;
        } else {
            throw std::runtime_error("unknown argument: " + arg);
        }
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    Options opts;
    try {
        if (!parse_args(argc, argv, opts)) {
            return 0;
        }
    } catch (const std::exception& ex) {
        std::cerr << ex.what() << '\n';
        print_usage();
        return 1;
    }

    if (opts.model == "?") {
        auto db = epson::PrinterConfigDatabase::load_embedded_default();
        for (const auto& model : db.valid_models()) {
            std::cout << model << '\n';
        }
        return 0;
    }

    if (opts.model.empty() || opts.hostname.empty()) {
        std::cerr << "Model and address are required.\n";
        print_usage();
        return 1;
    }

    try {
        epson::PrinterConfigDatabase db = epson::PrinterConfigDatabase::load_embedded_default();
        if (!opts.config_path.empty()) {
            const auto external = epson::PrinterConfigDatabase::load_from_file(opts.config_path);
            if (opts.override_config) {
                db.replace(external);
            } else {
                db.merge(external);
            }
        }

        epson::EpsonPrinter printer(db, opts.model, opts.hostname, opts.port, opts.dry_run);
        printer.set_timeout_ms(opts.timeout_ms);
        printer.set_retries(opts.retries);

        if (!printer.has_model()) {
            std::cout << epson::wrap_text(
                "Unknown printer. Valid printers: " +
                [&]() {
                    std::string joined;
                    for (const auto& model : printer.valid_models()) {
                        if (!joined.empty()) {
                            joined += ", ";
                        }
                        joined += model;
                    }
                    return joined;
                }()) << '\n';
            return 1;
        }

        bool print_opt = false;

        if (!opts.ws_to_string.empty()) {
            print_opt = true;
            std::cout << printer.write_sequence_to_string(opts.ws_to_string) << '\n';
        }
        if (opts.reset_waste_ink) {
            print_opt = true;
            std::cout << (printer.reset_waste_ink_levels()
                ? "Reset waste ink levels done.\n"
                : "Failed to reset waste ink levels. Check configuration.\n");
        }
        if (opts.temp_reset_waste) {
            print_opt = true;
            std::cout << (printer.temporary_reset_waste()
                ? "Temporary reset waste ink levels done.\n"
                : "Failed to temporarily reset waste ink levels.\n");
        }
        if (opts.detect_key) {
            print_opt = true;
            if (const auto key = printer.brute_force_read_key()) {
                std::cout << "read_key found: [" << (*key)[0] << ", " << (*key)[1] << "]\n";
                std::cout << "List of known keys:\n";
                for (const auto& line : printer.list_known_keys()) {
                    std::cout << line << '\n';
                }
            } else {
                std::cout << "Could not detect read_key.\n";
            }
        }
        if (opts.ftrt_year >= 0) {
            print_opt = true;
            std::cout << (printer.write_first_ti_received_time(opts.ftrt_year, opts.ftrt_month, opts.ftrt_day)
                ? "Write first TI received time done.\n"
                : "Failed to write first TI received time. Check configuration.\n");
        }
        if (opts.poweroff_minutes >= 0) {
            print_opt = true;
            std::cout << (printer.write_poweroff_timer(opts.poweroff_minutes)
                ? "Write power off timer done (" + std::to_string(opts.poweroff_minutes) + " minutes).\n"
                : "Failed to write power off timer. Check configuration.\n");
        }
        if (opts.dump_start >= 0) {
            print_opt = true;
            const auto dump = printer.dump_eeprom(opts.dump_start, opts.dump_end);
            for (int addr = opts.dump_start; addr <= opts.dump_end; ++addr) {
                const auto& value = dump[static_cast<std::size_t>(addr - opts.dump_start)];
                if (!value) {
                    std::cout << "EEPROM_ADDR 0x" << std::hex << std::uppercase << addr
                              << std::dec << " = " << std::setw(3) << addr << ":   --\n";
                } else {
                    std::cout << "EEPROM_ADDR 0x" << std::hex << std::uppercase << addr
                              << std::dec << " = " << std::setw(3) << addr << ": 0x"
                              << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
                              << *value << std::dec << '\n';
                }
            }
        }
        if (!opts.query.empty()) {
            print_opt = true;
            if (opts.query == "?") {
                std::cout << printer.stats().dump(2) << '\n';
            } else if (const auto stats = printer.get_stats(opts.query)) {
                std::cout << stats->dump(2) << '\n';
            } else if (const auto snmp = printer.get_snmp_info(opts.query); !snmp.empty()) {
                std::cout << snmp.dump(2) << '\n';
            } else {
                std::cout << "No information returned. Check printer definition.\n";
            }
        }
        if (!opts.read_eeprom.empty()) {
            print_opt = true;
            for (const auto& token : epson::split(opts.read_eeprom, ',')) {
                const auto addr = epson::parse_int_auto(epson::trim(token));
                if (!addr) {
                    std::cout << "invalid argument for read_eeprom\n";
                    return 1;
                }
                if (const auto value = printer.read_eeprom(*addr, "read_eeprom")) {
                    std::cout << "EEPROM_ADDR 0x" << std::hex << std::uppercase << *addr
                              << std::dec << " = " << std::setw(3) << *addr
                              << ": 0x" << *value << " = "
                              << std::stoi(*value, nullptr, 16) << '\n';
                } else {
                    std::cout << "EEPROM read error.\n";
                }
            }
        }
        if (!opts.write_eeprom.empty()) {
            print_opt = true;
            for (const auto& token : epson::split(opts.write_eeprom, ',')) {
                const auto colon = token.find(':');
                if (colon == std::string::npos) {
                    std::cout << "invalid argument for write_eeprom\n";
                    return 1;
                }
                const auto addr = epson::parse_int_auto(epson::trim(token.substr(0, colon)));
                const auto value = epson::parse_int_auto(epson::trim(token.substr(colon + 1)));
                if (!addr || !value || !printer.write_eeprom(*addr, *value, "write_eeprom")) {
                    std::cout << "invalid write operation\n";
                    return 1;
                }
            }
        }
        if (opts.info || !print_opt) {
            std::cout << printer.stats().dump(2) << '\n';
        }
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << '\n';
        return 1;
    }

    return 0;
}
