#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace epson {

using Bytes = std::vector<std::uint8_t>;

// Generates Epson ESC/P2 maintenance command sequences.
// Ported from epson_escp2.epson_encode.EpsonEscp2 (maintenance subset only).
class EscP2 {
public:
    EscP2();

    // Common printer sequences.
    const Bytes LF{0x0A};
    const Bytes SP{0x20};
    const Bytes NUL{0x00};
    const Bytes FF{0x0C};
    const Bytes INITIALIZE_PRINTER{0x1B, 0x40};

    // Epson-specific sequences (filled in the constructor).
    Bytes EXIT_PACKET_MODE;
    Bytes ENTER_D4;
    Bytes REMOTE_MODE;
    Bytes ENTER_REMOTE_MODE;
    Bytes EXIT_REMOTE_MODE;
    Bytes JOB_START;
    Bytes JOB_END;
    Bytes PRINT_NOZZLE_CHECK;
    Bytes VERSION_INFORMATION;
    Bytes LD;

    // Builds a Remote Mode command: 2-char cmd + little-endian length + args.
    Bytes remote_cmd(const std::string& cmd, const Bytes& args) const;

    // Synchronizes the printer RTC with the current local time (TI command).
    Bytes set_timer() const;

    // Nozzle-check print pattern. type=0 standard, type=1 alternative.
    Bytes check_nozzles(int type = 0) const;

    // Head-cleaning routine. Returns std::nullopt on invalid parameters.
    std::optional<Bytes> clean_nozzles(int group_index, bool power_clean = false,
                                       int has_alt_mode = -1) const;

    // One-page color test pattern (optimized for XP-200/205/410).
    Bytes test_color_pattern(bool use_black23 = false) const;
};

// Converts a hex string (no separators) into raw bytes.
Bytes hex_to_bytes(const std::string& hex);

}  // namespace epson
