# epson_print_conf (C++ port)

A native C++17 reimplementation of the original Python
[`epson_print_conf`](../README.md) project. It talks to Epson inkjet printers
over SNMP to read/write EEPROM values (waste-ink counters, serial number,
Wi-Fi MAC, timers, ...) and drives maintenance printing (nozzle check, head
cleaning, color test pattern) over the LPR protocol.

The port has **no runtime dependency on Python** and only pulls in
[`nlohmann/json`](https://github.com/nlohmann/json) (fetched automatically by
CMake). A cross-platform Qt6 GUI is built when Qt6 is available.

## Features

- **Custom SNMPv1 client** – BER-encoded GET requests over UDP, no `net-snmp`
  dependency.
- **EEPROM read/write** – Epson `EPSON-CTRL` commands wrapped in SNMP OIDs,
  including read-key brute forcing.
- **Status parsing** – decodes the proprietary `@BDC ST2` status messages into
  JSON.
- **Printer configuration database** – per-model parameters loaded from
  `data/printer_config.json`.
- **Printer discovery** – multi-threaded scan of the local network.
- **LPR / ESC-P2 maintenance printing** – nozzle check, head cleaning (with
  Power Clean and alternative mode), XP-200 color test pattern and paper-feed
  tests.
- **Interfaces** – CLI (`epson_print_conf`), discovery tool (`find_printers`)
  and an optional Qt6 GUI (`epson_print_conf_gui`).

## Project layout

```
cpp/
├── CMakeLists.txt                 # Build definition (lib + tools + GUI)
├── build-msys.sh                  # Convenience build script for MSYS UCRT64
├── cmake/
│   └── FetchDependencies.cmake    # Fetches nlohmann/json
├── data/
│   └── printer_config.json        # Per-model configuration database
├── include/epson_print_conf/      # Public headers
│   ├── snmp_client.hpp            # SNMPv1 UDP client
│   ├── printer_config.hpp         # Config database structures
│   ├── epson_printer.hpp          # Core EpsonPrinter API
│   ├── status_parser.hpp          # ST2 status decoding
│   ├── discovery.hpp              # Network scanning
│   ├── escp2.hpp                  # ESC/P2 maintenance command encoder
│   ├── lpr_client.hpp             # RFC 1179 LPR / RAW print client
│   └── util.hpp                   # String / parsing helpers
├── src/                           # Implementations of the above
├── tools/
│   ├── main.cpp                   # CLI entry point
│   └── find_printers_main.cpp     # Discovery CLI entry point
└── gui/                           # Qt6 GUI
    ├── gui_main.cpp
    ├── main_window.{hpp,cpp}
    └── function_task.hpp          # QThread worker for background tasks
```

## Requirements

- A C++17 compiler (GCC, Clang or MSVC)
- CMake ≥ 3.16
- Internet access on the first configure (to fetch `nlohmann/json`)
- Optional: Qt6 (`Widgets` component) for the GUI

## Building

### Generic (any platform)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Binaries are produced in `build/` (or `build/cpp/` when built from the repo
root):

- `epson_print_conf`      – CLI tool
- `find_printers`         – network discovery
- `epson_print_conf_gui`  – Qt6 GUI (only if Qt6 is found)

To skip the GUI even when Qt6 is installed:

```bash
cmake -S . -B build -DBUILD_GUI=OFF
```

### Windows / MSYS2 (UCRT64)

Install the toolchain and Qt6 in an MSYS2 UCRT64 shell:

```bash
pacman -S mingw-w64-ucrt-x86_64-toolchain \
          mingw-w64-ucrt-x86_64-cmake \
          mingw-w64-ucrt-x86_64-ninja \
          mingw-w64-ucrt-x86_64-qt6-base
```

Then run the helper script (configures with Ninja and the UCRT64 toolchain):

```bash
./build-msys.sh
```

When running the resulting `.exe` files, make sure `/ucrt64/bin` is on the
`PATH` so the runtime DLLs (e.g. `libstdc++-6.dll`, Qt6) are found.

## CLI usage

```
Usage: epson_print_conf -m MODEL -a HOSTNAME [options]

Options:
  -m, --model MODEL              Printer model (use ? to list models)
  -a, --address HOSTNAME         Printer IP or hostname
  -p, --port PORT                SNMP port (default 161)
  -i, --info                     Print all printer information
  -q, --query QUERY              Print specific information (use ? for all)
      --reset_waste_ink          Reset waste ink levels
      --temp_reset_waste_ink     Temporary reset waste ink levels
      --detect-key               Detect read_key via brute force
  -R, --read-eeprom ADDRS        Read EEPROM addresses (comma-separated)
  -W, --write-eeprom PAIRS       Write EEPROM (addr:value,...)
  -e START END                   Dump EEPROM range
      --write-first-ti-received-time Y M D
      --write-poweroff-timer MINUTES
  -S, --write-sequence-to-string SEQ
  -P, --config PATH              Printer config JSON path
  -O, --override                 Replace default config with -P file
      --dry-run                  Dry-run write operations
  -t, --timeout SECONDS          SNMP timeout
  -r, --retries N                SNMP retries
  -d, --debug                    Verbose output
  -h, --help                     Show help
```

### Examples

List supported models:

```bash
epson_print_conf -m "?"
```

Show all information for a printer:

```bash
epson_print_conf -m "XP-205 207 Series" -a 192.168.1.87 -i
```

Read a couple of EEPROM addresses:

```bash
epson_print_conf -m "XP-205 207 Series" -a 192.168.1.87 -R 0x14,0x15
```

Reset the waste-ink counters:

```bash
epson_print_conf -m "XP-205 207 Series" -a 192.168.1.87 --reset_waste_ink
```

### Discovery

Scan every local subnet, or restrict to an IP prefix / probe a single host:

```bash
find_printers            # scan all local /24 subnets
find_printers 192.168.1  # only scan the 192.168.1.0/24 subnet
find_printers 192.168.1.87   # probe a single address
```

The result is printed as a JSON array of `{ip, hostname, name}` objects.

## GUI

`epson_print_conf_gui` mirrors the original Tkinter interface: model selection,
IP entry, status query, waste-ink reset, EEPROM read/write, timer/MAC/serial
editing, printer discovery, and the **Clean Nozzles** / **Print Tests**
maintenance dialogs. All network operations run on background threads to keep
the UI responsive.

## Configuration database

`data/printer_config.json` holds the per-model parameters (read/write keys,
waste-ink addresses, statistics, ...). It is generated from the Python
`PRINTER_CONFIG` structure via [`tools/export_config.py`](../tools/export_config.py),
which uses AST parsing so no Python runtime dependencies are required.

Pass a custom database at runtime with `-P/--config` (merged with the built-in
one, or replacing it entirely with `-O/--override`).

## Notes & limitations

- Writing EEPROM values (waste-ink reset, serial number, etc.) is inherently
  model-specific. Use `--dry-run` to preview writes, and only proceed if the
  model is correctly identified.
- `parse_devices.py` (external XML/TOML printer-database import) has not been
  ported yet.

## License

Same license as the parent project. See the repository root for details.
