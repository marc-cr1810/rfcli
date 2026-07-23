#pragma once

#include "rfcli/cli/color.hpp"
#include "rfcli/clock_controller.hpp"
#include "rfcli/rfdc_controller.hpp"

namespace rfcli::cli
{

// Runs the requested diagnostic groups (system/devicetree, clock subsystem, RF
// data converter) and prints results as coloured text or, when json_mode is
// set, a single JSON document. When a controller pointer is supplied it is
// reused; otherwise one is constructed from gpio/dev_id for the duration.
// Returns 1 if any check failed, 0 otherwise.
auto run_diagnostic_checks(color_t clr, bool check_sys, bool check_clk, bool check_dc,
                           unsigned gpio, unsigned dev_id,
                           rfcli::clock_controller_t* cc_ptr = nullptr,
                           rfcli::rfdc_controller_t* rc_ptr = nullptr,
                           bool json_mode = false) -> int;

} // namespace rfcli::cli
