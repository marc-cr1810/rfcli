#include "rfcli/cli/diagnostics.hpp"

#include "rfcli/cli/json_out.hpp"

#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <print>
#include <string>
#include <vector>

namespace rfcli::cli
{

namespace
{

using chip_e = rfcli::chip_e;
using clock_controller_t = rfcli::clock_controller_t;
using converter_type_e = rfcli::converter_type_e;
using rfdc_controller_t = rfcli::rfdc_controller_t;

struct check_summary_t
{
  int passed = 0;
  int warnings = 0;
  int failed = 0;
};

struct check_record_t
{
  std::string category;
  std::string item;
  int status;
  std::string detail;
};

// XRFdc tile-status encodings (from XRFdc_TileStatus, filled by XRFdc_GetIPStatus).
// TileState counts up the power-on sequence; 15 (0xF) is fully operational.
// PLLState carries the PLL_LOCKED status bit: 1 = locked, 0 = unlocked.
constexpr unsigned rfdc_tile_operational = 15;
constexpr unsigned rfdc_pll_locked = 1;

auto print_check(color_t clr, const std::string& category, const std::string& item, int status, const std::string& detail, check_summary_t& summary, std::vector<check_record_t>* records = nullptr) -> void
{
  if (records != nullptr)
  {
    records->push_back({category, item, status, detail});
  }

  if (status == 0)
  {
    summary.passed++;
  }
  else if (status == 1)
  {
    summary.warnings++;
  }
  else if (status == 2)
  {
    summary.failed++;
  }

  // Records are non-null only in JSON mode, where we suppress the text lines.
  // In text mode records is null, so we always print regardless of colour.
  if (clr.enabled or not records)
  {
    // Print text output
    std::print("  ");
    if (status == 0)
    {
      std::print("[{}PASS{}] ", clr.bold_green(), clr.reset());
    }
    else if (status == 1)
    {
      std::print("[{}WARN{}] ", clr.bold_yellow(), clr.reset());
    }
    else if (status == 2)
    {
      std::print("[{}FAIL{}] ", clr.bold_red(), clr.reset());
    }
    else
    {
      std::print("[{}INFO{}] ", clr.dim(), clr.reset());
    }

    std::print("{}{: <12}{} {: <28}", clr.bold_cyan(), category, clr.reset(), item);
    if (not detail.empty())
    {
      std::print(" {}({}){}", clr.dim(), detail, clr.reset());
    }
    std::println();
  }
}

} // namespace

auto run_diagnostic_checks(color_t clr, bool check_sys, bool check_clk, bool check_dc, unsigned gpio, unsigned dev_id, clock_controller_t* cc_ptr, rfdc_controller_t* rc_ptr, bool json_mode) -> int
{
  check_summary_t summary;
  std::vector<check_record_t> records;
  // Records are only collected to build the JSON payload. In text mode we leave
  // the pointer null so print_check emits human-readable lines regardless of
  // whether stdout is a colour-capable TTY (see the guard in print_check).
  std::vector<check_record_t>* rec = json_mode ? &records : nullptr;
  color_t text_clr = json_mode ? color_t{false} : clr;

  if (check_sys)
  {
    if (not json_mode)
    {
      std::println("{}--- System & Devicetree Diagnostics ---{}", clr.bold_magenta(), clr.reset());
    }

    // 1. FPGA Manager State
    std::ifstream fpga_file("/sys/class/fpga_manager/fpga0/state");
    if (fpga_file.is_open())
    {
      std::string state;
      fpga_file >> state;
      if (state == "operating")
      {
        print_check(text_clr, "FPGA", "Bitstream Operating State", 0, "operating", summary, rec);
      }
      else
      {
        print_check(text_clr, "FPGA", "Bitstream Operating State", 2, "state is '" + state + "', expected 'operating'", summary, rec);
      }
    }
    else
    {
      print_check(text_clr, "FPGA", "Bitstream Operating State", 1, "/sys/class/fpga_manager/fpga0/state unreadable or mock host", summary, rec);
    }

    // 2. Devicetree Node & Platform Driver
    std::error_code ec;
    bool driver_found = std::filesystem::exists("/sys/bus/platform/drivers/xrfds", ec);
    bool dt_found = std::filesystem::exists("/sys/firmware/devicetree/base", ec) or std::filesystem::exists("/proc/device-tree", ec);

    if (driver_found)
    {
      print_check(text_clr, "Devicetree", "xrfds Platform Driver", 0, "driver registered in sysfs", summary, rec);
    }
    else if (dt_found)
    {
      print_check(text_clr, "Devicetree", "xrfds Platform Driver", 1, "devicetree present but xrfds driver binding missing", summary, rec);
    }
    else
    {
      print_check(text_clr, "Devicetree", "xrfds Platform Driver", 1, "sysfs devicetree path not found (mock host)", summary, rec);
    }

    // 3. UIO Nodes
    std::size_t uio_count = 0;
    if (std::filesystem::exists("/dev", ec))
    {
      for (const auto& entry : std::filesystem::directory_iterator("/dev", ec))
      {
        if (entry.path().filename().string().starts_with("uio"))
        {
          uio_count++;
        }
      }
    }
    if (uio_count > 0)
    {
      print_check(text_clr, "Libmetal", "/dev/uio* Node Availability", 0, "found " + std::to_string(uio_count) + " device(s)", summary, rec);
    }
    else
    {
      print_check(text_clr, "Libmetal", "/dev/uio* Node Availability", 1, "no /dev/uio* devices found in /dev", summary, rec);
    }
    if (not json_mode)
    {
      std::println();
    }
  }

  if (check_clk)
  {
    if (not json_mode)
    {
      std::println("{}--- Clock Subsystem (xrfclk) Diagnostics ---{}", clr.bold_magenta(), clr.reset());
    }
    try
    {
      std::unique_ptr<clock_controller_t> local_cc;
      clock_controller_t* cc = cc_ptr;
      if (cc == nullptr)
      {
        local_cc = std::make_unique<clock_controller_t>(gpio);
        cc = local_cc.get();
      }

      print_check(text_clr, "Clock", "xrfclk Driver Init", 0, "GPIO " + std::to_string(gpio), summary, rec);

      bool lmk_p1 = cc->lmk_pll1_locked();
      bool lmk_p2 = cc->lmk_pll2_locked();
      bool lmx1 = cc->lmx_locked(chip_e::lmx1);
      bool lmx2 = cc->lmx_locked(chip_e::lmx2);

      print_check(text_clr, "Clock", "LMK04828 PLL1 Lock", lmk_p1 ? 0 : 1, lmk_p1 ? "LOCKED" : "UNLOCKED - check CLK104 ref input", summary, rec);
      print_check(text_clr, "Clock", "LMK04828 PLL2 Lock", lmk_p2 ? 0 : 1, lmk_p2 ? "LOCKED" : "UNLOCKED - check VCXO/preset", summary, rec);
      print_check(text_clr, "Clock", "LMX2594 #1 Lock", lmx1 ? 0 : 1, lmx1 ? "LOCKED" : "UNLOCKED", summary, rec);
      print_check(text_clr, "Clock", "LMX2594 #2 Lock", lmx2 ? 0 : 1, lmx2 ? "LOCKED" : "UNLOCKED", summary, rec);
    }
    catch (const std::exception& e)
    {
      print_check(text_clr, "Clock", "xrfclk Driver Init", 2, std::string("Failed: ") + e.what(), summary, rec);
    }
    if (not json_mode)
    {
      std::println();
    }
  }

  if (check_dc)
  {
    if (not json_mode)
    {
      std::println("{}--- RF Data Converter (xrfdc) Diagnostics ---{}", clr.bold_magenta(), clr.reset());
    }
    try
    {
      std::unique_ptr<rfdc_controller_t> local_rc;
      rfdc_controller_t* rc = rc_ptr;
      if (rc == nullptr)
      {
        local_rc = std::make_unique<rfdc_controller_t>(dev_id);
        rc = local_rc.get();
      }

      print_check(text_clr, "RFDC", "xrfdc Driver Init", 0, "Device ID " + std::to_string(dev_id), summary, rec);

      auto statuses = rc->get_tile_status();
      for (const auto& ts : statuses)
      {
        std::string type_str = (ts.type == converter_type_e::adc) ? "ADC" : "DAC";
        std::string label = type_str + " Tile " + std::to_string(ts.tile);

        if (not ts.enabled)
        {
          print_check(text_clr, "RFDC", label, 3, "Disabled in Vivado IP design", summary, rec);
          continue;
        }

        if (ts.tile_state == rfdc_tile_operational)
        {
          print_check(text_clr, "RFDC", label + " Startup", 0, "State 15/15: Fully Operational", summary, rec);
        }
        else
        {
          print_check(text_clr, "RFDC", label + " Startup", 2, "State " + std::to_string(ts.tile_state) + "/15: Incomplete", summary, rec);
        }

        if (ts.pll_state == rfdc_pll_locked)
        {
          print_check(text_clr, "RFDC", label + " PLL", 0, "LOCKED", summary, rec);
        }
        else
        {
          print_check(text_clr, "RFDC", label + " PLL", 2, "UNLOCKED - check reference clock", summary, rec);
        }
      }
    }
    catch (const std::exception& e)
    {
      print_check(text_clr, "RFDC", "xrfdc Driver Init", 2, std::string("Failed: ") + e.what(), summary, rec);
    }
    if (not json_mode)
    {
      std::println();
    }
  }

  if (json_mode)
  {
    std::println("{{");
    std::println("  \"summary\": {{");
    std::println("    \"passed\": {},", summary.passed);
    std::println("    \"warnings\": {},", summary.warnings);
    std::println("    \"failed\": {}", summary.failed);
    std::println("  }},");
    std::println("  \"checks\": [");
    println_comma_separated(records, [&](const auto& r) {
      const char* status_str = (r.status == 0) ? "PASS" : (r.status == 1) ? "WARN" : (r.status == 2) ? "FAIL" : "INFO";
      std::print("    {{\"category\": \"{}\", \"item\": \"{}\", \"status\": \"{}\", \"detail\": \"{}\"}}",
                 json_escape(r.category),
                 json_escape(r.item),
                 status_str,
                 json_escape(r.detail));
    });
    std::println("  ]");
    std::println("}}");
  }
  else
  {
    std::println("{}Diagnostic Summary:{} {}{} passed{}, {}{} warnings{}, {}{} failed{}",
                 clr.white(), clr.reset(),
                 clr.bold_green(), summary.passed, clr.reset(),
                 summary.warnings > 0 ? clr.bold_yellow() : clr.dim(), summary.warnings, clr.reset(),
                 summary.failed > 0 ? clr.bold_red() : clr.dim(), summary.failed, clr.reset());
  }

  return summary.failed > 0 ? 1 : 0;
}

} // namespace rfcli::cli
