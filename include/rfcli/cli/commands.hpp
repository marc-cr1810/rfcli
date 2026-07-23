#pragma once

#include "rfcli/cli/color.hpp"
#include "rfcli/cli/parsers.hpp"
#include "rfcli/config.hpp"

#include <string>

namespace rfcli::cli
{

// Each cmd_* handler implements one top-level subcommand. They read parsed
// arguments through `parsers`, act on the hardware controllers, and return the
// process exit code. Hardware errors are allowed to propagate; main() catches
// them. Usage errors call fail(), which exits directly.

// Full diagnostic sweep (system + clock + dc).
auto cmd_check(const cli_parsers_t& parsers, const app_config_t& cfg, color_t clr, bool json_output) -> int;

// Apply the full hardware configuration (clock presets + RFdc) from config.
auto cmd_apply(const cli_parsers_t& parsers, const app_config_t& cfg, const std::string& resolved_config_path, bool json_output) -> int;

// `config` subtree (currently just `config show`).
auto cmd_config(const cli_parsers_t& parsers, const app_config_t& cfg, const std::string& resolved_config_path, color_t clr, bool json_output) -> int;

// `clock` subtree (status/monitor/read/write/set-*/preset/check).
auto cmd_clock(const cli_parsers_t& parsers, const app_config_t& cfg, const std::string& resolved_config_path, color_t clr, bool json_output) -> int;

// `dc` subtree (channels/tile-status/lifecycle/get-set families/mts/check).
auto cmd_dc(const cli_parsers_t& parsers, const app_config_t& cfg, const std::string& resolved_config_path, color_t clr, bool json_output) -> int;

} // namespace rfcli::cli
