#pragma once
#include <span>
#include <string>
namespace artminer::app {
// UTF-8 arguments exclude the executable and "discovery" prefix.
[[nodiscard]] int run_discovery_command(std::span<const std::string> arguments);
void print_discovery_help();
}
