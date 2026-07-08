#pragma once

#include <functional>
#include <string>
#include <vector>

namespace epson {

struct DiscoveredPrinter {
    std::string ip;
    std::string hostname;
};

// Scans the local network(s) for hosts with common printer ports open.
// If filter is a full IP it probes only that host; if it is a prefix it limits
// scanning to matching local subnets. progress is called with (done, total).
std::vector<DiscoveredPrinter> discover_printers(
    const std::string& filter = {},
    const std::function<void(int, int)>& progress = {});

}  // namespace epson
