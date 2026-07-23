#pragma once

#include "rfcli/cli/color.hpp"
#include "rfcli/clock_controller.hpp"
#include "rfcli/rfdc_controller.hpp"

namespace rfcli::cli
{

// Prints LMK/LMX PLL lock status, either as JSON or a coloured text table.
auto print_status(rfcli::clock_controller_t& cc, bool json_mode, color_t clr) -> void;

// Prints the outcome of an MTS run for the tiles named by `tiles_mask`, either
// as JSON or a coloured text summary.
auto print_mts_result(const rfcli::mts_result_t& r, unsigned tiles_mask, bool json_mode, color_t clr) -> void;

} // namespace rfcli::cli
