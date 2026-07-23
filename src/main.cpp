#include <argparse/argparse.hpp>

#include "rfcli/clock_controller.hpp"
#include "rfcli/config.hpp"
#include "rfcli/preset_table.hpp"
#include "rfcli/rfdc_controller.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <memory>
#include <optional>
#include <print>
#include <ranges>
#include <sstream>
#include <string>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <vector>

namespace
{

using chip_e = rfcli::chip_e;
using clock_controller_t = rfcli::clock_controller_t;
using converter_type_e = rfcli::converter_type_e;
using rfdc_controller_t = rfcli::rfdc_controller_t;

struct color_t
{
  bool enabled = false;

  auto reset() const -> const char* { return enabled ? "\033[0m" : ""; }
  auto bold() const -> const char* { return enabled ? "\033[1m" : ""; }
  auto dim() const -> const char* { return enabled ? "\033[90m" : ""; }
  auto cyan() const -> const char* { return enabled ? "\033[36m" : ""; }
  auto bold_cyan() const -> const char* { return enabled ? "\033[1;36m" : ""; }
  auto green() const -> const char* { return enabled ? "\033[32m" : ""; }
  auto bold_green() const -> const char* { return enabled ? "\033[1;32m" : ""; }
  auto magenta() const -> const char* { return enabled ? "\033[35m" : ""; }
  auto bold_magenta() const -> const char* { return enabled ? "\033[1;35m" : ""; }
  auto yellow() const -> const char* { return enabled ? "\033[33m" : ""; }
  auto bold_yellow() const -> const char* { return enabled ? "\033[1;33m" : ""; }
  auto red() const -> const char* { return enabled ? "\033[31m" : ""; }
  auto bold_red() const -> const char* { return enabled ? "\033[1;31m" : ""; }
  auto white() const -> const char* { return enabled ? "\033[1;37m" : ""; }
};

auto use_color(bool force_no_color = false) -> bool
{
  if (force_no_color or std::getenv("NO_COLOR") != nullptr)
  {
    return false;
  }
  return isatty(fileno(stdout)) != 0;
}

auto json_escape(const std::string& s) -> std::string
{
  std::ostringstream o;
  for (char c : s)
  {
    switch (c)
    {
      case '"': o << "\\\""; break;
      case '\\': o << "\\\\"; break;
      case '\b': o << "\\b"; break;
      case '\f': o << "\\f"; break;
      case '\n': o << "\\n"; break;
      case '\r': o << "\\r"; break;
      case '\t': o << "\\t"; break;
      default:
        if (static_cast<unsigned char>(c) <= 0x1f)
        {
          o << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(c);
        }
        else
        {
          o << c;
        }
    }
  }
  return o.str();
}

// Prints the body of a pretty-printed JSON array: calls emit(element) for each
// item (emit should print the element's text with no trailing separator or
// newline), appends a "," after every item except the last, and terminates
// each item with a newline.
template <std::ranges::sized_range R, typename Emit>
auto println_comma_separated(const R& items, Emit emit) -> void
{
  const auto count = std::ssize(items);
  for (auto&& [i, item] : std::views::enumerate(items))
  {
    emit(item);
    std::println("{}", i + 1 < count ? "," : "");
  }
}

std::vector<std::unique_ptr<argparse::ArgumentParser>> g_parsers;

auto make_parser(const std::string& name) -> argparse::ArgumentParser&
{
  g_parsers.push_back(std::make_unique<argparse::ArgumentParser>(name, "", argparse::default_arguments::help));
  return *g_parsers.back();
}

auto command_aliases() -> const std::unordered_map<std::string, std::string>&
{
  static const std::unordered_map<std::string, std::string> aliases = {
    {"chk", "check"},
    {"mon", "monitor"},
    {"decim", "decimation"},
    {"interp", "interpolation"},
    {"fabdiv", "fab-clk-div"},
    {"fabrate", "fabric-rate"},
    {"nyq", "nyquist"},
    {"cdelay", "coarse-delay"},
    {"cal-mode", "calibration-mode"},
    {"decoder", "decoder-mode"},
    {"vop", "output-current"},
    {"thresh", "threshold"},
    {"tstatus", "tile-status"},
    {"bstatus", "block-status"},
    {"up", "startup"},
    {"down", "shutdown"},
  };
  return aliases;
}

[[noreturn]] auto fail(const std::string& message) -> void
{
  color_t clr{use_color()};
  std::println(stderr, "{}error: {}{}", clr.bold_red(), clr.reset(), message);
  std::println(stderr, "Run 'rfcli --help' for usage.");
  std::exit(2);
}

auto tile_or_all(const std::string& s) -> int
{
  if (s == "all")
  {
    return -1;
  }
  try
  {
    std::size_t pos = 0;
    int v = std::stoi(s, &pos);
    if (pos != s.size() || v < 0)
    {
      throw std::invalid_argument(s);
    }
    return v;
  }
  catch (...)
  {
    fail("expected a tile number (0-3) or 'all', got '" + s + "'");
  }
}

auto frequency_token_to_mhz(const std::string& token) -> std::optional<std::string>
{
  struct unit_suffix_t
  {
    const char* suffix;
    double to_mhz;
  };
  static const unit_suffix_t units[] = {
    {"ghz", 1000.0},
    {"mhz", 1.0},
    {"khz", 0.001},
    {"hz", 0.000001},
  };

  std::string lower = token;
  std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

  for (const auto& u : units)
  {
    std::size_t len = std::strlen(u.suffix);
    if (lower.size() <= len || lower.compare(lower.size() - len, len, u.suffix) != 0)
    {
      continue;
    }
    std::string numeric_part = token.substr(0, token.size() - len);
    try
    {
      std::size_t pos = 0;
      double value = std::stod(numeric_part, &pos);
      if (pos != numeric_part.size())
      {
        return std::nullopt;
      }
      std::ostringstream oss;
      oss.precision(15);
      oss << (value * u.to_mhz);
      return oss.str();
    }
    catch (...)
    {
      return std::nullopt;
    }
  }
  return std::nullopt;
}

auto print_status(clock_controller_t& cc, bool json_mode, color_t clr) -> void
{
  bool lmk_p1 = cc.lmk_pll1_locked();
  bool lmk_p2 = cc.lmk_pll2_locked();
  bool lmx1 = cc.lmx_locked(chip_e::lmx1);
  bool lmx2 = cc.lmx_locked(chip_e::lmx2);

  if (json_mode)
  {
    std::println("{{\n  \"lmk\": {{\n    \"pll1\": \"{}\",\n    \"pll2\": \"{}\"\n  }},\n  \"lmx1\": {{\n    \"pll\": \"{}\"\n  }},\n  \"lmx2\": {{\n    \"pll\": \"{}\"\n  }}\n}}",
                 lmk_p1 ? "locked" : "unlocked",
                 lmk_p2 ? "locked" : "unlocked",
                 lmx1 ? "locked" : "unlocked",
                 lmx2 ? "locked" : "unlocked");
    return;
  }

  auto badge_lock = [&](bool locked) {
    if (locked)
    {
      return std::string(clr.bold_green()) + "[ LOCKED ]" + clr.reset();
    }
    return std::string(clr.bold_red()) + "[UNLOCKED]" + clr.reset();
  };

  std::println("{}CHIP    PLL STATUS{}", clr.bold_cyan(), clr.reset());
  std::println("lmk     PLL1: {}  PLL2: {}", badge_lock(lmk_p1), badge_lock(lmk_p2));
  std::println("lmx1    {}", badge_lock(lmx1));
  std::println("lmx2    {}", badge_lock(lmx2));
}

auto print_mts_result(const rfcli::mts_result_t& r, unsigned tiles_mask, bool json_mode, color_t clr) -> void
{
  if (json_mode)
  {
    std::println("{{");
    std::println("  \"ok\": {},", r.ok ? "true" : "false");
    std::println("  \"raw_status\": {},", r.raw_status);
    std::print("  \"flag_names\": [");
    for (auto [i, name] : std::views::enumerate(r.flag_names))
    {
      std::print("{}\"{}\"", i > 0 ? ", " : "", json_escape(name));
    }
    std::println("],");
    std::println("  \"tiles\": [");
    bool first = true;
    for (unsigned i = 0; i < 4; ++i)
    {
      if ((tiles_mask >> i) & 1u)
      {
        std::print("{}    {{\"tile\": {}, \"latency\": {}, \"offset\": {}}}",
                   first ? "" : ",\n", i, r.latency[i], r.offset[i]);
        first = false;
      }
    }
    std::println("\n  ]");
    std::println("}}");
    return;
  }

  std::println("{}MTS Synchronization:{} {}{}{} (raw_status=0x{:x})",
               clr.bold_cyan(), clr.reset(),
               r.ok ? clr.bold_green() : clr.bold_red(),
               r.ok ? "[ OK ]" : "[FAILED]",
               clr.reset(),
               r.raw_status);
  if (not r.flag_names.empty())
  {
    std::print("  {}flags:{}", clr.yellow(), clr.reset());
    for (const auto& f : r.flag_names)
    {
      std::print(" {}{}{}", clr.bold_yellow(), f, clr.reset());
    }
    std::println();
  }
  for (unsigned i = 0; i < 4; ++i)
  {
    if ((tiles_mask >> i) & 1u)
    {
      std::println("  {}tile{}:{} latency={}{}{} offset={}{}{}",
                   clr.yellow(), i, clr.reset(),
                   clr.white(), r.latency[i], clr.reset(),
                   clr.white(), r.offset[i], clr.reset());
    }
  }
}

template <typename AddSelectors, typename AddValue>
auto add_get_set_family(argparse::ArgumentParser& parent, const std::string& name, const std::string& description, AddSelectors add_selectors, AddValue add_value) -> std::pair<argparse::ArgumentParser*, argparse::ArgumentParser*>
{
  auto& family = make_parser(name);
  family.add_description(description);
  auto& get_p = make_parser("get");
  add_selectors(get_p);
  family.add_subparser(get_p);

  auto& set_p = make_parser("set");
  add_selectors(set_p);
  add_value(set_p);
  family.add_subparser(set_p);

  parent.add_subparser(family);
  return {&get_p, &set_p};
}

auto sel_type_tile_block(argparse::ArgumentParser& p) -> void
{
  p.add_argument("type").choices("adc", "dac").help("adc or dac");
  p.add_argument("tile").scan<'u', unsigned>().help("tile index 0-3");
  p.add_argument("block").scan<'u', unsigned>().help("block index 0-3");
}

auto sel_tile_block(argparse::ArgumentParser& p) -> void
{
  p.add_argument("tile").scan<'u', unsigned>().help("tile index 0-3");
  p.add_argument("block").scan<'u', unsigned>().help("block index 0-3");
}

auto sel_type_tile(argparse::ArgumentParser& p) -> void
{
  p.add_argument("type").choices("adc", "dac").help("adc or dac");
  p.add_argument("tile").scan<'u', unsigned>().help("tile index 0-3");
}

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

auto run_diagnostic_checks(color_t clr, bool check_sys, bool check_clk, bool check_dc, unsigned gpio, unsigned dev_id, clock_controller_t* cc_ptr = nullptr, rfdc_controller_t* rc_ptr = nullptr, bool json_mode = false) -> int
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

} // namespace

int main(int argc, char** argv)
{
  bool json_output = false;
  bool force_no_color = false;

  std::vector<std::string> raw_args(argv, argv + argc);
  std::vector<std::string> args;
  args.reserve(raw_args.size());

  for (const auto& arg : raw_args)
  {
    if (arg == "--json" or arg == "-j")
    {
      json_output = true;
      continue;
    }
    if (arg == "--no-color")
    {
      force_no_color = true;
      continue;
    }

    auto it = command_aliases().find(arg);
    if (it != command_aliases().end())
    {
      args.push_back(it->second);
      continue;
    }
    if (auto rewritten = frequency_token_to_mhz(arg))
    {
      args.push_back(*rewritten);
    }
    else
    {
      args.push_back(arg);
    }
  }

  color_t clr{use_color(force_no_color)};

  auto& program = make_parser("rfcli");
  program.add_description("RF clock and RF Data Converter control for the ZCU208 / CLK104");
  program.add_argument("-c", "--config").help("Path to app-wide configuration JSON file");

  auto& apply_p = make_parser("apply");
  apply_p.add_description("Apply full hardware configuration (clock presets + RFdc tiles/blocks/MTS) from config file");
  program.add_subparser(apply_p);

  auto& config_p = make_parser("config");
  config_p.add_description("Configuration file management and status");
  auto& config_show_p = make_parser("show");
  config_show_p.add_description("Display active configuration settings");
  config_show_p.add_argument("-d", "--detailed")
    .flag()
    .help("Display detailed breakdown of presets, tile PLLs, blocks, and MTS settings");
  config_p.add_subparser(config_show_p);
  program.add_subparser(config_p);

  auto& check_p = make_parser("check");
  check_p.add_description("Run full diagnostic check across system environment, devicetree, reference clocks, and RFdc tiles");
  program.add_subparser(check_p);

  // ---------------------------------------------------------------
  // clock domain (xrfclk)
  // ---------------------------------------------------------------
  auto& clock_p = make_parser("clock");
  clock_p.add_description("xrfclk: the reference clock chips (LMK04828 + two LMX2594 on the CLK104)");
  clock_p.add_argument("--gpio").scan<'u', unsigned>().help("(before the subcommand) Linux gpio for axi_gpio_spi_mux -- see README.md, 'Finding your GPIO id'");

  auto& status_p = make_parser("status");
  status_p.add_description("Print LMK/LMX1/LMX2 PLL lock status");
  clock_p.add_subparser(status_p);

  auto& clock_check_p = make_parser("check");
  clock_check_p.add_description("Run diagnostic check on clock subsystem");
  clock_p.add_subparser(clock_check_p);

  auto& monitor_p = make_parser("monitor");
  monitor_p.add_description("Poll status repeatedly until Ctrl-C");
  monitor_p.add_argument("--interval-ms").default_value(500u).scan<'u', unsigned>();
  clock_p.add_subparser(monitor_p);

  auto& read_p = make_parser("read");
  read_p.add_description("Read one register");
  read_p.add_argument("chip").choices("lmk", "lmx1", "lmx2").help("lmk, lmx1, or lmx2");
  read_p.add_argument("addr_hex").scan<'x', unsigned>().help("register address, hex");
  clock_p.add_subparser(read_p);

  auto& write_p = make_parser("write");
  write_p.add_description("Write one register");
  write_p.add_argument("chip").choices("lmk", "lmx1", "lmx2").help("lmk, lmx1, or lmx2");
  write_p.add_argument("addr_hex").scan<'x', unsigned>().help("register address, hex");
  write_p.add_argument("data_hex").scan<'x', unsigned>().help("register data, hex");
  clock_p.add_subparser(write_p);

  auto& set_one_p = make_parser("set-one");
  set_one_p.add_description("Load a pre-generated config onto one chip");
  set_one_p.add_argument("chip").choices("lmk", "lmx1", "lmx2").help("lmk, lmx1, or lmx2");
  set_one_p.add_argument("config_id").scan<'u', unsigned>().help("index into the pre-generated config table");
  clock_p.add_subparser(set_one_p);

  auto& set_all_p = make_parser("set-all");
  set_all_p.add_description("Load pre-generated configs onto all three chips");
  set_all_p.add_argument("lmk_id").scan<'u', unsigned>().help("config id for the LMK04828");
  set_all_p.add_argument("lmx1_id").scan<'u', unsigned>().help("config id for LMX2594 #1");
  set_all_p.add_argument("lmx2_id").scan<'u', unsigned>().help("config id for LMX2594 #2");
  clock_p.add_subparser(set_all_p);

  auto& preset_p = make_parser("preset");
  preset_p.add_description("Named clock configs from a mapping file");
  auto& preset_list_p = make_parser("list");
  preset_list_p.add_description("List named presets from a mapping file");
  preset_list_p.add_argument("--file").help("preset mapping file (defaults to active config file)");
  preset_p.add_subparser(preset_list_p);
  auto& preset_apply_p = make_parser("apply");
  preset_apply_p.add_description("Apply a named preset");
  preset_apply_p.add_argument("name").help("preset name from the mapping file");
  preset_apply_p.add_argument("--file").help("preset mapping file (defaults to active config file)");
  preset_p.add_subparser(preset_apply_p);
  clock_p.add_subparser(preset_p);

  program.add_subparser(clock_p);

  // ---------------------------------------------------------------
  // dc domain (xrfdc)
  // ---------------------------------------------------------------
  auto& dc_p = make_parser("dc");
  dc_p.add_description("xrfdc: the RF Data Converter tiles (NCO/mixer, calibration, MTS, ...)");
  dc_p.add_epilog("Shorthand aliases: mon, decim, interp, fabdiv, fabrate, nyq, cdelay, cal-mode, decoder, vop, thresh, tstatus, bstatus, up, down -- see README.md.");
  dc_p.add_argument("--device-id").scan<'u', unsigned>().help("(before the subcommand) which RFdc IP instance, if more than one");

  auto& dc_apply_p = make_parser("apply");
  dc_apply_p.add_description("Apply RFdc configuration profile from config file");
  dc_p.add_subparser(dc_apply_p);

  auto& dc_check_p = make_parser("check");
  dc_check_p.add_description("Run diagnostic check on RF Data Converter tiles");
  dc_p.add_subparser(dc_check_p);

  auto& channels_p = make_parser("channels");
  channels_p.add_description("List every (tile,block) slot and whether it's enabled");
  dc_p.add_subparser(channels_p);

  auto& tile_status_p = make_parser("tile-status");
  tile_status_p.add_description("Per-tile enable/state/PLL for all 8 tiles");
  dc_p.add_subparser(tile_status_p);

  auto& block_status_p = make_parser("block-status");
  block_status_p.add_description("Per-block FIFO/data-path clock status");
  sel_type_tile_block(block_status_p);
  dc_p.add_subparser(block_status_p);

  auto add_lifecycle = [&](const std::string& name, const std::string& desc) -> argparse::ArgumentParser& {
    auto& p = make_parser(name);
    p.add_description(desc);
    p.add_argument("type").choices("adc", "dac").help("adc or dac");
    p.add_argument("tile").help("tile index 0-3, or 'all'");
    dc_p.add_subparser(p);
    return p;
  };
  auto& startup_p = add_lifecycle("startup", "XRFdc_StartUp");
  auto& shutdown_p = add_lifecycle("shutdown", "XRFdc_Shutdown");
  auto& reset_p = add_lifecycle("reset", "XRFdc_Reset");

  auto [pll_get_p, pll_set_p] = add_get_set_family(dc_p, "pll", "Tile PLL: lock status/config (get), reconfigure clock source (set)", sel_type_tile, [](argparse::ArgumentParser& p) {
    p.add_argument("source").choices("internal", "external").help("clock source");
    p.add_argument("ref_clk_mhz").scan<'g', double>().help("MHz (or a value with hz/khz/mhz/ghz suffix, e.g. 2.4ghz)");
    p.add_argument("sample_rate_mhz").scan<'g', double>().help("MHz (or a value with hz/khz/mhz/ghz suffix, e.g. 2.94912ghz)");
  });

  auto [nco_get_p, nco_set_p] = add_get_set_family(dc_p, "nco", "NCO frequency (read-modify-write: only the frequency changes)", sel_type_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("freq_mhz").scan<'g', double>().help("MHz (or a value with hz/khz/mhz/ghz suffix, e.g. -2.4ghz)");
  });

  auto [decim_get_p, decim_set_p] = add_get_set_family(dc_p, "decimation", "ADC decimation factor", sel_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("factor").scan<'u', unsigned>().help("0 (off) or one of 1/2/3/4/5/6/8/10/12/16/20/24/40");
  });

  auto [interp_get_p, interp_set_p] = add_get_set_family(dc_p, "interpolation", "DAC interpolation factor", sel_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("factor").scan<'u', unsigned>().help("0 (off) or one of 1/2/3/4/5/6/8/10/12/16/20/24/40");
  });

  auto [fifo_get_p, fifo_set_p] = add_get_set_family(dc_p, "fifo", "Tile-level FIFO enable", sel_type_tile, [](argparse::ArgumentParser& p) {
    p.add_argument("enable").scan<'u', unsigned>().help("0 or 1");
  });

  auto [fabdiv_get_p, fabdiv_set_p] = add_get_set_family(dc_p, "fab-clk-div", "Fabric clock divider", sel_type_tile, [](argparse::ArgumentParser& p) {
    p.add_argument("divisor").scan<'u', unsigned>().help("one of 1/2/4/8/16");
  });

  auto [fabrate_get_p, fabrate_set_p] = add_get_set_family(dc_p, "fabric-rate", "Fabric valid-words-per-cycle rate", sel_type_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("words").scan<'u', unsigned>().help("fabric valid words per cycle");
  });

  auto [nyq_get_p, nyq_set_p] = add_get_set_family(dc_p, "nyquist", "Nyquist zone", sel_type_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("zone").choices("odd", "even").help("odd or even");
  });

  auto [qmc_get_p, qmc_set_p] = add_get_set_family(dc_p, "qmc", "Gain/phase/offset correction (read-modify-write)", sel_type_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("gain_enable").scan<'u', unsigned>().help("0 or 1");
    p.add_argument("gain").scan<'g', double>().help("gain correction factor");
    p.add_argument("phase_enable").scan<'u', unsigned>().help("0 or 1");
    p.add_argument("phase").scan<'g', double>().help("phase correction factor");
    p.add_argument("offset").scan<'g', double>().help("offset correction factor");
  });

  auto [cdelay_get_p, cdelay_set_p] = add_get_set_family(dc_p, "coarse-delay", "Coarse delay (read-modify-write)", sel_type_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("delay").scan<'u', unsigned>().help("coarse delay value");
  });

  auto [calmode_get_p, calmode_set_p] = add_get_set_family(dc_p, "calibration-mode", "ADC calibration mode", sel_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("mode").scan<'u', unsigned>().help("0 (auto), 1, or 2");
  });

  auto [invsinc_get_p, invsinc_set_p] = add_get_set_family(dc_p, "inv-sinc", "DAC inverse-sinc FIR (second Nyquist zone)", sel_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("mode").scan<'u', unsigned>().help("inverse-sinc FIR mode");
  });

  auto [thresh_get_p, thresh_set_p] = add_get_set_family(
    dc_p, "threshold", "ADC threshold detector (0 or 1) under/over values",
    [](argparse::ArgumentParser& p) {
      p.add_argument("tile").scan<'u', unsigned>().help("tile index 0-3");
      p.add_argument("block").scan<'u', unsigned>().help("block index 0-3");
      p.add_argument("index").scan<'u', unsigned>().help("0 or 1");
    },
    [](argparse::ArgumentParser& p) {
      p.add_argument("under").scan<'u', unsigned>().help("threshold-under code");
      p.add_argument("over").scan<'u', unsigned>().help("threshold-over code");
    });

  auto [decoder_get_p, decoder_set_p] = add_get_set_family(dc_p, "decoder-mode", "DAC decoder mode", sel_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("mode").scan<'u', unsigned>().help("1 (max-snr) or 2 (max-linearity)");
  });

  auto [outcurr_get_p, outcurr_set_p] = add_get_set_family(dc_p, "output-current", "DAC output current (XRFdc_SetDACVOP)", sel_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("microamps").scan<'u', unsigned>().help("microamps (inferred unit -- see README)");
  });

  auto& mts_p = make_parser("mts");
  mts_p.add_description("Multi-Tile Synchronization");
  auto& mts_sync_p = make_parser("sync");
  mts_sync_p.add_description("Run MTS for a tile group (bitmask) against a reference tile");
  mts_sync_p.add_argument("type").choices("adc", "dac").help("adc or dac");
  mts_sync_p.add_argument("tiles_mask_hex").scan<'x', unsigned>().help("bitmask of participating tiles, hex (e.g. 3 = tiles 0,1)");
  mts_sync_p.add_argument("ref_tile").scan<'u', unsigned>().help("reference tile index 0-3");
  mts_p.add_subparser(mts_sync_p);
  auto& mts_enabled_p = make_parser("enabled");
  mts_enabled_p.add_description("Check whether MTS is enabled for a tile");
  mts_enabled_p.add_argument("type").choices("adc", "dac").help("adc or dac");
  mts_enabled_p.add_argument("tile").scan<'u', unsigned>().help("tile index 0-3");
  mts_p.add_subparser(mts_enabled_p);
  dc_p.add_subparser(mts_p);

  program.add_subparser(dc_p);

  try
  {
    program.parse_args(args);
  }
  catch (const std::exception& e)
  {
    fail(e.what());
  }

  std::optional<std::string> explicit_cfg;
  if (program.is_used("--config"))
  {
    explicit_cfg = program.get<std::string>("--config");
  }
  auto cfg_res = rfcli::load_default_config(explicit_cfg);
  if (not cfg_res)
  {
    fail("failed to load configuration: " + cfg_res.error());
  }
  rfcli::app_config_t cfg = std::move(cfg_res->config);
  const std::string resolved_config_path = cfg_res->source_path.string();

  auto get_gpio_id = [&]() -> unsigned {
    if (clock_p.is_used("--gpio"))
    {
      return clock_p.get<unsigned>("--gpio");
    }
    if (cfg.hardware and cfg.hardware->gpio)
    {
      return *cfg.hardware->gpio;
    }
    fail("missing required --gpio option (or 'hardware.gpio' in config file)");
  };

  auto get_device_id = [&]() -> unsigned {
    if (dc_p.is_used("--device-id"))
    {
      return dc_p.get<unsigned>("--device-id");
    }
    if (cfg.hardware and cfg.hardware->device_id)
    {
      return *cfg.hardware->device_id;
    }
    return 0u;
  };

  try
  {
    if (program.is_subcommand_used("check"))
    {
      // The top-level `check` has no --gpio/--device-id flags of its own (the
      // clock/dc subparsers are not active here), so resolve from config and
      // fall back to sensible defaults rather than failing.
      unsigned gpio = 481;
      if (cfg.hardware and cfg.hardware->gpio)
      {
        gpio = *cfg.hardware->gpio;
      }
      unsigned dev_id = get_device_id();
      return run_diagnostic_checks(clr, true, true, true, gpio, dev_id, nullptr, nullptr, json_output);
    }
    else if (program.is_subcommand_used("apply"))
    {
      unsigned gpio = get_gpio_id();
      unsigned dev_id = get_device_id();
      clock_controller_t cc(gpio);
      rfdc_controller_t rc(dev_id);
      rfcli::apply_config(cfg, &cc, &rc, true, true);
      std::println("successfully applied configuration from {}", resolved_config_path.empty() ? "(in-memory defaults)" : resolved_config_path.c_str());
      return 0;
    }
    else if (program.is_subcommand_used("config"))
    {
      if (config_p.is_subcommand_used("show"))
      {
        bool detailed = config_show_p.get<bool>("-d");

        if (json_output)
        {
          std::println("{{");
          std::println("  \"active_config_file\": {},", resolved_config_path.empty() ? "null" : ("\"" + json_escape(resolved_config_path) + "\""));
          if (cfg.hardware)
          {
            std::println("  \"hardware\": {{");
            std::println("    \"gpio\": {},", cfg.hardware->gpio ? std::to_string(*cfg.hardware->gpio) : "null");
            std::println("    \"device_id\": {}", cfg.hardware->device_id ? std::to_string(*cfg.hardware->device_id) : "null");
            std::println("  }},");
          }
          if (cfg.clock)
          {
            std::println("  \"clock\": {{");
            std::println("    \"default_preset\": {},", cfg.clock->default_preset ? ("\"" + json_escape(*cfg.clock->default_preset) + "\"") : "null");
            std::println("    \"presets_count\": {}", cfg.clock->presets.size());
            std::println("  }},");
          }
          if (cfg.dc)
          {
            std::println("  \"dc\": {{");
            std::println("    \"tiles_count\": {}", cfg.dc->tiles.size());
            std::println("  }}");
          }
          std::println("}}");
          return 0;
        }

        std::println("{}=== Active Configuration ==={}", clr.bold_cyan(), clr.reset());
        if (not resolved_config_path.empty())
        {
          std::println("{}Active Config File:{} {}{}{}", clr.bold_yellow(), clr.reset(), clr.white(), resolved_config_path, clr.reset());
        }
        else
        {
          std::println("{}Active Config File:{} {}(using internal defaults){}", clr.bold_yellow(), clr.reset(), clr.dim(), clr.reset());
        }
        if (cfg.hardware)
        {
          if (cfg.hardware->gpio)
          {
            std::println("  {}hardware.gpio:{} {}{}{}", clr.cyan(), clr.reset(), clr.yellow(), *cfg.hardware->gpio, clr.reset());
          }
          if (cfg.hardware->device_id)
          {
            std::println("  {}hardware.device_id:{} {}{}{}", clr.cyan(), clr.reset(), clr.yellow(), *cfg.hardware->device_id, clr.reset());
          }
        }
        if (cfg.clock and cfg.clock->default_preset)
        {
          std::println("  {}clock.default_preset:{} {}{}{}", clr.cyan(), clr.reset(), clr.yellow(), *cfg.clock->default_preset, clr.reset());
        }
        if (cfg.clock)
        {
          std::println("  {}clock.presets:{} {}{} presets loaded{}", clr.cyan(), clr.reset(), clr.yellow(), cfg.clock->presets.size(), clr.reset());
          if (detailed)
          {
            for (const auto& [name, p] : cfg.clock->presets)
            {
              if (p.description)
              {
                std::println("    {}{}{}: lmk={}{}{} lmx1={}{}{} lmx2={}{}{} {}({}){}",
                             clr.bold_yellow(), name, clr.reset(),
                             clr.green(), p.lmk_index, clr.reset(),
                             clr.green(), p.lmx1_index, clr.reset(),
                             clr.green(), p.lmx2_index, clr.reset(),
                             clr.dim(), *p.description, clr.reset());
              }
              else
              {
                std::println("    {}{}{}: lmk={}{}{} lmx1={}{}{} lmx2={}{}{}",
                             clr.bold_yellow(), name, clr.reset(),
                             clr.green(), p.lmk_index, clr.reset(),
                             clr.green(), p.lmx1_index, clr.reset(),
                             clr.green(), p.lmx2_index, clr.reset());
              }
            }
          }
        }
        if (cfg.dc)
        {
          std::println("  {}dc.tiles:{} {}{} tiles configured{}", clr.cyan(), clr.reset(), clr.yellow(), cfg.dc->tiles.size(), clr.reset());
          if (detailed)
          {
            for (const auto& t : cfg.dc->tiles)
            {
              std::string type_upper = t.type;
              std::ranges::transform(type_upper, type_upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
              const char* tile_color = (t.type == "adc") ? clr.bold_green() : clr.bold_magenta();
              if (t.description)
              {
                std::println("    {}{} tile{} {} {}({}){}:", tile_color, type_upper, t.tile, clr.reset(), clr.dim(), *t.description, clr.reset());
              }
              else
              {
                std::println("    {}{} tile{}{}:", tile_color, type_upper, t.tile, clr.reset());
              }
              if (t.pll)
              {
                std::println("      {}pll:{} source={}{}{} ref_clk={}{:.2f}{} MHz sample_rate={}{:.2f}{} MHz",
                             clr.yellow(), clr.reset(),
                             clr.white(), t.pll->source, clr.reset(),
                             clr.white(), t.pll->ref_clk_mhz, clr.reset(),
                             clr.white(), t.pll->sample_rate_mhz, clr.reset());
              }
              for (const auto& b : t.blocks)
              {
                if (b.description)
                {
                  std::print("      {}block{} {} {}({}){}:", clr.yellow(), b.block, clr.reset(), clr.dim(), *b.description, clr.reset());
                }
                else
                {
                  std::print("      {}block{}{}:", clr.yellow(), b.block, clr.reset());
                }
                if (b.nco_freq_mhz)
                {
                  std::print(" nco_freq={}{:.2f}{} MHz", clr.white(), *b.nco_freq_mhz, clr.reset());
                }
                if (b.decimation)
                {
                  std::print(" decimation={}{}{}", clr.white(), *b.decimation, clr.reset());
                }
                if (b.interpolation)
                {
                  std::print(" interpolation={}{}{}", clr.white(), *b.interpolation, clr.reset());
                }
                if (b.nyquist_zone)
                {
                  std::print(" nyquist_zone={}{}{}", clr.white(), *b.nyquist_zone, clr.reset());
                }
                if (b.inv_sinc)
                {
                  std::print(" inv_sinc={}{}{}", clr.white(), *b.inv_sinc, clr.reset());
                }
                std::println();
              }
            }
            if (cfg.dc->mts)
            {
              std::println("  {}dc.mts:{}", clr.cyan(), clr.reset());
              if (cfg.dc->mts->adc_mask)
              {
                std::println("    adc_mask: {}0x{:x}{} {}(ref_tile: {}){}", clr.white(), *cfg.dc->mts->adc_mask, clr.reset(), clr.dim(), cfg.dc->mts->adc_ref_tile.value_or(0), clr.reset());
              }
              if (cfg.dc->mts->dac_mask)
              {
                std::println("    dac_mask: {}0x{:x}{} {}(ref_tile: {}){}", clr.white(), *cfg.dc->mts->dac_mask, clr.reset(), clr.dim(), cfg.dc->mts->dac_ref_tile.value_or(0), clr.reset());
              }
            }
          }
        }
        return 0;
      }
      else
      {
        fail("config requires a subcommand: 'show'");
      }
    }
    else if (program.is_subcommand_used("clock"))
    {
      clock_controller_t cc(get_gpio_id());

      if (clock_p.is_subcommand_used("check"))
      {
        return run_diagnostic_checks(clr, false, true, false, get_gpio_id(), 0, &cc, nullptr, json_output);
      }
      else if (clock_p.is_subcommand_used("status"))
      {
        print_status(cc, json_output, clr);
      }
      else if (clock_p.is_subcommand_used("monitor"))
      {
        unsigned interval_ms = monitor_p.get<unsigned>("--interval-ms");
        for (;;)
        {
          print_status(cc, json_output, clr);
          if (not json_output)
          {
            std::println("-----------------------------------");
          }
          std::fflush(stdout);
          std::this_thread::sleep_for(std::chrono::milliseconds(interval_ms));
        }
      }
      else if (clock_p.is_subcommand_used("read"))
      {
        chip_e chip = *rfcli::chip_from_string(read_p.get<std::string>("chip"));
        unsigned data = cc.read_reg(chip, read_p.get<unsigned>("addr_hex"));
        if (json_output)
        {
          std::println("{{\"chip\": \"{}\", \"addr\": \"0x{:x}\", \"data\": \"0x{:04x}\", \"value\": {}}}",
                       read_p.get<std::string>("chip"),
                       read_p.get<unsigned>("addr_hex"),
                       data, data);
        }
        else
        {
          std::println("0x{:04x}", data);
        }
      }
      else if (clock_p.is_subcommand_used("write"))
      {
        chip_e chip = *rfcli::chip_from_string(write_p.get<std::string>("chip"));
        cc.write_reg(chip, write_p.get<unsigned>("addr_hex"), write_p.get<unsigned>("data_hex"));
      }
      else if (clock_p.is_subcommand_used("set-one"))
      {
        chip_e chip = *rfcli::chip_from_string(set_one_p.get<std::string>("chip"));
        cc.set_one(chip, set_one_p.get<unsigned>("config_id"));
      }
      else if (clock_p.is_subcommand_used("set-all"))
      {
        cc.set_all(set_all_p.get<unsigned>("lmk_id"), set_all_p.get<unsigned>("lmx1_id"), set_all_p.get<unsigned>("lmx2_id"));
      }
      else if (clock_p.is_subcommand_used("preset"))
      {
        if (preset_p.is_subcommand_used("list"))
        {
          std::vector<rfcli::clock_preset_t> presets;
          if (preset_list_p.is_used("--file"))
          {
            auto presets_res = rfcli::load_presets(preset_list_p.get<std::string>("--file"));
            if (not presets_res)
            {
              fail(presets_res.error());
            }
            presets = std::move(*presets_res);
          }
          else if (cfg.clock and not cfg.clock->presets.empty())
          {
            for (const auto& [name, p] : cfg.clock->presets)
            {
              presets.push_back({name, p.lmk_index, p.lmx1_index, p.lmx2_index, p.description.value_or("")});
            }
          }
          else
          {
            fail("no preset file specified via --file and no presets in active config");
          }

          if (json_output)
          {
            std::println("[");
            println_comma_separated(presets, [&](const auto& p) {
              std::println("  {{");
              std::println("    \"name\": \"{}\",", json_escape(p.name));
              std::println("    \"lmk\": {},", p.lmk_id);
              std::println("    \"lmx1\": {},", p.lmx1_id);
              std::println("    \"lmx2\": {},", p.lmx2_id);
              std::println("    \"description\": \"{}\"", json_escape(p.description));
              std::print("  }}");
            });
            std::println("]");
          }
          else
          {
            std::println("{}{: <26} {: <5} {: <5} {: <5} {}{}",
                         clr.bold_cyan(), "PRESET NAME", "LMK", "LMX1", "LMX2", "DESCRIPTION", clr.reset());
            for (const auto& p : presets)
            {
              std::println("{}{: <26}{} {}{: <5}{} {}{: <5}{} {}{: <5}{} {}{}{}",
                           clr.bold_yellow(), p.name, clr.reset(),
                           clr.green(), p.lmk_id, clr.reset(),
                           clr.green(), p.lmx1_id, clr.reset(),
                           clr.green(), p.lmx2_id, clr.reset(),
                           clr.dim(), p.description, clr.reset());
            }
          }
        }
        else if (preset_p.is_subcommand_used("apply"))
        {
          std::vector<rfcli::clock_preset_t> presets;
          std::string source;
          if (preset_apply_p.is_used("--file"))
          {
            source = preset_apply_p.get<std::string>("--file");
            auto presets_res = rfcli::load_presets(source);
            if (not presets_res)
            {
              fail(presets_res.error());
            }
            presets = std::move(*presets_res);
          }
          else if (cfg.clock and not cfg.clock->presets.empty())
          {
            source = resolved_config_path;
            for (const auto& [name, p] : cfg.clock->presets)
            {
              presets.push_back({name, p.lmk_index, p.lmx1_index, p.lmx2_index, p.description.value_or("")});
            }
          }
          else
          {
            fail("no preset file specified via --file and no presets in active config");
          }
          auto p = rfcli::find_preset(presets, preset_apply_p.get<std::string>("name"));
          if (not p)
          {
            fail("no preset named '" + preset_apply_p.get<std::string>("name") + "' in " + source);
          }
          cc.set_all(p->lmk_id, p->lmx1_id, p->lmx2_id);
          std::println("applied preset '{}'", p->name);
        }
        else
        {
          fail("preset requires a subcommand: 'list' or 'apply'");
        }
      }
      else
      {
        fail("clock requires a command -- see 'rfcli clock --help'");
      }
    }
    else if (program.is_subcommand_used("dc"))
    {
      rfdc_controller_t rc(get_device_id());

      auto type_of = [](argparse::ArgumentParser& p) {
        return p.get<std::string>("type") == "adc" ? converter_type_e::adc : converter_type_e::dac;
      };

      if (dc_p.is_subcommand_used("check"))
      {
        return run_diagnostic_checks(clr, false, false, true, 0, get_device_id(), nullptr, &rc, json_output);
      }
      else if (dc_p.is_subcommand_used("apply"))
      {
        rfcli::apply_config(cfg, nullptr, &rc, false, true);
        std::println("successfully applied RFdc configuration from {}", resolved_config_path.empty() ? "(in-memory defaults)" : resolved_config_path);
      }
      else if (dc_p.is_subcommand_used("channels"))
      {
        auto channels = rc.list_channels();
        unsigned adc_enabled = 0, dac_enabled = 0, adc_total = 0, dac_total = 0;
        for (const auto& c : channels)
        {
          (c.type == converter_type_e::adc ? adc_total : dac_total)++;
          if (c.enabled)
          {
            (c.type == converter_type_e::adc ? adc_enabled : dac_enabled)++;
          }
        }

        if (json_output)
        {
          std::println("{{");
          std::println("  \"summary\": {{");
          std::println("    \"adc_enabled\": {},", adc_enabled);
          std::println("    \"adc_total\": {},", adc_total);
          std::println("    \"dac_enabled\": {},", dac_enabled);
          std::println("    \"dac_total\": {}", dac_total);
          std::println("  }},");
          std::println("  \"channels\": [");
          println_comma_separated(channels, [&](const auto& c) {
            std::print("    {{\"type\": \"{}\", \"tile\": {}, \"block\": {}, \"enabled\": {}}}",
                       c.type == converter_type_e::adc ? "adc" : "dac",
                       c.tile, c.block,
                       c.enabled ? "true" : "false");
          });
          std::println("  ]");
          std::println("}}");
        }
        else
        {
          std::println("{}{: <5} {: <5} {: <6} {}{}",
                       clr.bold_cyan(), "TYPE", "TILE", "BLOCK", "STATUS", clr.reset());
          for (const auto& c : channels)
          {
            const char* type_color = c.type == converter_type_e::adc ? clr.bold_green() : clr.bold_magenta();
            const char* type_name = c.type == converter_type_e::adc ? "ADC" : "DAC";
            const char* status_str = c.enabled ? "enabled" : "disabled";
            const char* status_color = c.enabled ? clr.green() : clr.dim();
            std::println("{}{: <5}{} {: <5} {: <6} {}{}{}",
                         type_color, type_name, clr.reset(),
                         c.tile, c.block,
                         status_color, status_str, clr.reset());
          }
          std::println("-----------------------------------");
          std::println("{}ADC:{} {}{} of {} slots enabled{}  |  {}DAC:{} {}{} of {} slots enabled{}",
                       clr.bold_green(), clr.reset(), clr.yellow(), adc_enabled, adc_total, clr.reset(),
                       clr.bold_magenta(), clr.reset(), clr.yellow(), dac_enabled, dac_total, clr.reset());
        }
      }
      else if (dc_p.is_subcommand_used("tile-status"))
      {
        auto statuses = rc.get_tile_status();
        if (json_output)
        {
          std::println("[");
          println_comma_separated(statuses, [&](const auto& t) {
            std::println("  {{");
            std::println("    \"type\": \"{}\",", t.type == converter_type_e::adc ? "adc" : "dac");
            std::println("    \"tile\": {},", t.tile);
            std::println("    \"enabled\": {},", t.enabled ? "true" : "false");
            std::println("    \"tile_state\": {},", t.tile_state);
            std::println("    \"block_status_mask\": {},", t.block_status_mask);
            std::println("    \"power_up_state\": {},", t.power_up_state);
            std::println("    \"pll_state\": {},", t.pll_state);
            std::println("    \"pll_locked\": {}", t.pll_state == 1 ? "true" : "false");
            std::print("  }}");
          });
          std::println("]");
        }
        else
        {
          std::println("{}{: <5} {: <5} {: <8} {: <8} {: <11} {: <10} {}{}",
                       clr.bold_cyan(), "TYPE", "TILE", "ENABLED", "STATE", "BLOCK MASK", "POWER UP", "PLL", clr.reset());
          for (const auto& t : statuses)
          {
            const char* type_color = t.type == converter_type_e::adc ? clr.bold_green() : clr.bold_magenta();
            const char* type_name = t.type == converter_type_e::adc ? "ADC" : "DAC";
            const char* en_color = t.enabled ? clr.green() : clr.dim();
            const char* pll_badge = t.pll_state == 1 ? "LOCKED" : "UNLOCKED";
            const char* pll_color = t.pll_state == 1 ? clr.green() : clr.bold_red();
            std::println("{}{: <5}{} {: <5} {}{: <8}{} {}{: <8}{} {}0x{: <9x}{} {}{: <10}{} {}{}{}",
                         type_color, type_name, clr.reset(),
                         t.tile,
                         en_color, t.enabled ? "yes" : "no", clr.reset(),
                         clr.white(), t.tile_state, clr.reset(),
                         clr.white(), t.block_status_mask, clr.reset(),
                         clr.white(), t.power_up_state, clr.reset(),
                         pll_color, pll_badge, clr.reset());
          }
        }
      }
      else if (dc_p.is_subcommand_used("block-status"))
      {
        converter_type_e type = type_of(block_status_p);
        unsigned tile = block_status_p.get<unsigned>("tile");
        unsigned block = block_status_p.get<unsigned>("block");
        auto s = rc.get_block_status(type, tile, block);

        if (json_output)
        {
          std::println("{{\n  \"type\": \"{}\",\n  \"tile\": {},\n  \"block\": {},\n  \"data_path_clocks_ok\": {},\n  \"fifo_enabled\": {},\n  \"fifo_flags_asserted\": {}\n}}",
                       type == converter_type_e::adc ? "adc" : "dac",
                       tile, block,
                       s.data_path_clocks_ok ? "true" : "false",
                       s.fifo_enabled ? "true" : "false",
                       s.fifo_flags_asserted ? "true" : "false");
        }
        else
        {
          const char* type_str = (type == converter_type_e::adc) ? "ADC" : "DAC";
          std::println("{}Block Status ({} Tile {} Block {}):{}", clr.bold_cyan(), type_str, tile, block, clr.reset());
          std::println("  Data Path Clocks: {}{}{}", s.data_path_clocks_ok ? clr.bold_green() : clr.bold_red(), s.data_path_clocks_ok ? "[ OK ]" : "[FAIL]", clr.reset());
          std::println("  FIFO Enabled:     {}{}{}", s.fifo_enabled ? clr.green() : clr.dim(), s.fifo_enabled ? "[ YES ]" : "[ NO ]", clr.reset());
          std::println("  FIFO Flags:       {}{}{}", s.fifo_flags_asserted ? clr.bold_red() : clr.green(), s.fifo_flags_asserted ? "[ALERT]" : "[ OK ]", clr.reset());
        }
      }
      else if (dc_p.is_subcommand_used(startup_p) || dc_p.is_subcommand_used(shutdown_p) || dc_p.is_subcommand_used(reset_p))
      {
        argparse::ArgumentParser& p = dc_p.is_subcommand_used(startup_p) ? startup_p : dc_p.is_subcommand_used(shutdown_p) ? shutdown_p : reset_p;
        converter_type_e type = type_of(p);
        int tile = tile_or_all(p.get<std::string>("tile"));
        if (&p == &startup_p)
        {
          rc.tile_startup(type, tile);
        }
        else if (&p == &shutdown_p)
        {
          rc.tile_shutdown(type, tile);
        }
        else
        {
          rc.tile_reset(type, tile);
        }
      }
      else if (dc_p.is_subcommand_used("pll"))
      {
        argparse::ArgumentParser* active = dc_p.at<argparse::ArgumentParser>("pll").is_subcommand_used("get") ? pll_get_p : pll_set_p;
        converter_type_e type = type_of(*active);
        unsigned tile = active->get<unsigned>("tile");
        if (active == pll_set_p)
        {
          bool internal = active->get<std::string>("source") == "internal";
          rc.configure_pll(type, tile, internal, active->get<double>("ref_clk_mhz"), active->get<double>("sample_rate_mhz"));
        }
        else
        {
          auto status = rc.get_pll_status(type, tile);
          auto config = rc.get_pll_config(type, tile);
          if (json_output)
          {
            std::println("{{\n  \"type\": \"{}\",\n  \"tile\": {},\n  \"locked\": {},\n  \"source\": \"{}\",\n  \"ref_clk_mhz\": {:.6f},\n  \"sample_rate_mhz\": {:.6f},\n  \"ref_div\": {},\n  \"fb_div\": {},\n  \"out_div\": {}\n}}",
                         type == converter_type_e::adc ? "adc" : "dac",
                         tile,
                         status.locked ? "true" : "false",
                         status.using_internal_pll ? "internal" : "external",
                         config.ref_clk_freq_mhz,
                         config.sample_rate_mhz,
                         config.ref_clk_divider,
                         config.feedback_divider,
                         config.output_divider);
          }
          else
          {
            const char* type_str = (type == converter_type_e::adc) ? "ADC" : "DAC";
            std::println("{}PLL Status ({} Tile {}):{}", clr.bold_cyan(), type_str, tile, clr.reset());
            std::println("  Lock Status:   {}{}{}", status.locked ? clr.bold_green() : clr.bold_red(), status.locked ? "[ LOCKED ]" : "[UNLOCKED]", clr.reset());
            std::println("  Clock Source:  {}{}{}", clr.yellow(), status.using_internal_pll ? "internal" : "external", clr.reset());
            std::println("  Ref Clock:     {}{:.6f} MHz{}", clr.white(), config.ref_clk_freq_mhz, clr.reset());
            std::println("  Sample Rate:   {}{:.6f} MHz{}", clr.white(), config.sample_rate_mhz, clr.reset());
            std::println("  Ref Divider:   {}{}{}", clr.white(), config.ref_clk_divider, clr.reset());
            std::println("  FB Divider:    {}{}{}", clr.white(), config.feedback_divider, clr.reset());
            std::println("  Out Divider:   {}{}{}", clr.white(), config.output_divider, clr.reset());
          }
        }
      }
      else if (dc_p.is_subcommand_used("nco"))
      {
        argparse::ArgumentParser* active = dc_p.at<argparse::ArgumentParser>("nco").is_subcommand_used("get") ? nco_get_p : nco_set_p;
        converter_type_e type = type_of(*active);
        unsigned tile = active->get<unsigned>("tile");
        unsigned block = active->get<unsigned>("block");
        if (active == nco_set_p)
        {
          rc.set_nco_freq_mhz(type, tile, block, active->get<double>("freq_mhz"));
        }
        else
        {
          auto m = rc.get_mixer(type, tile, block);
          if (json_output)
          {
            std::println("{{\n  \"type\": \"{}\",\n  \"tile\": {},\n  \"block\": {},\n  \"freq_mhz\": {:.6f},\n  \"phase_deg\": {:.4f},\n  \"mixer_type\": \"{}\",\n  \"mixer_mode\": \"{}\",\n  \"coarse_mix\": \"{}\"\n}}",
                         type == converter_type_e::adc ? "adc" : "dac",
                         tile, block, m.freq_mhz, m.phase_offset_deg,
                         json_escape(m.mixer_type), json_escape(m.mixer_mode), json_escape(m.coarse_mix));
          }
          else
          {
            const char* type_str = (type == converter_type_e::adc) ? "ADC" : "DAC";
            std::println("{}NCO Configuration ({} Tile {} Block {}):{}", clr.bold_cyan(), type_str, tile, block, clr.reset());
            std::println("  Frequency:     {}{:.6f} MHz{}", clr.yellow(), m.freq_mhz, clr.reset());
            std::println("  Phase Offset:  {}{:.4f} deg{}", clr.white(), m.phase_offset_deg, clr.reset());
            std::println("  Mixer Type:    {}{}{}", clr.white(), m.mixer_type, clr.reset());
            std::println("  Mixer Mode:    {}{}{}", clr.white(), m.mixer_mode, clr.reset());
            std::println("  Coarse Mix:    {}{}{}", clr.white(), m.coarse_mix, clr.reset());
          }
        }
      }
      else if (dc_p.is_subcommand_used("decimation") || dc_p.is_subcommand_used("interpolation"))
      {
        bool is_decim = dc_p.is_subcommand_used("decimation");
        auto& fam = dc_p.at<argparse::ArgumentParser>(is_decim ? "decimation" : "interpolation");
        argparse::ArgumentParser* active = fam.is_subcommand_used("get") ? (is_decim ? decim_get_p : interp_get_p) : (is_decim ? decim_set_p : interp_set_p);
        unsigned tile = active->get<unsigned>("tile");
        unsigned block = active->get<unsigned>("block");
        bool is_set = (is_decim ? active == decim_set_p : active == interp_set_p);
        if (is_set)
        {
          unsigned factor = active->get<unsigned>("factor");
          if (is_decim)
          {
            rc.set_decimation(tile, block, factor);
          }
          else
          {
            rc.set_interpolation(tile, block, factor);
          }
        }
        else
        {
          unsigned factor = is_decim ? rc.get_decimation(tile, block) : rc.get_interpolation(tile, block);
          if (json_output)
          {
            std::println("{{\"tile\": {}, \"block\": {}, \"{}\": {}}}", tile, block, is_decim ? "decimation" : "interpolation", factor);
          }
          else
          {
            std::println("{}", factor);
          }
        }
      }
      else if (dc_p.is_subcommand_used("fifo"))
      {
        argparse::ArgumentParser* active = dc_p.at<argparse::ArgumentParser>("fifo").is_subcommand_used("get") ? fifo_get_p : fifo_set_p;
        converter_type_e type = type_of(*active);
        unsigned tile = active->get<unsigned>("tile");
        if (active == fifo_set_p)
        {
          rc.set_fifo_enabled(type, tile, active->get<unsigned>("enable") != 0);
        }
        else
        {
          bool enabled = rc.get_fifo_enabled(type, tile);
          if (json_output)
          {
            std::println("{{\"type\": \"{}\", \"tile\": {}, \"fifo_enabled\": {}}}", type == converter_type_e::adc ? "adc" : "dac", tile, enabled ? "true" : "false");
          }
          else
          {
            std::println("{}", enabled ? 1 : 0);
          }
        }
      }
      else if (dc_p.is_subcommand_used("fab-clk-div"))
      {
        argparse::ArgumentParser* active = dc_p.at<argparse::ArgumentParser>("fab-clk-div").is_subcommand_used("get") ? fabdiv_get_p : fabdiv_set_p;
        converter_type_e type = type_of(*active);
        unsigned tile = active->get<unsigned>("tile");
        if (active == fabdiv_set_p)
        {
          rc.set_fab_clk_div(type, tile, active->get<unsigned>("divisor"));
        }
        else
        {
          unsigned div = rc.get_fab_clk_div(type, tile);
          if (json_output)
          {
            std::println("{{\"type\": \"{}\", \"tile\": {}, \"fab_clk_div\": {}}}", type == converter_type_e::adc ? "adc" : "dac", tile, div);
          }
          else
          {
            std::println("{}", div);
          }
        }
      }
      else if (dc_p.is_subcommand_used("fabric-rate"))
      {
        argparse::ArgumentParser* active = dc_p.at<argparse::ArgumentParser>("fabric-rate").is_subcommand_used("get") ? fabrate_get_p : fabrate_set_p;
        converter_type_e type = type_of(*active);
        unsigned tile = active->get<unsigned>("tile");
        unsigned block = active->get<unsigned>("block");
        if (active == fabrate_set_p)
        {
          rc.set_fabric_rate(type, tile, block, active->get<unsigned>("words"));
        }
        else
        {
          unsigned words = rc.get_fabric_rate(type, tile, block);
          if (json_output)
          {
            std::println("{{\"type\": \"{}\", \"tile\": {}, \"block\": {}, \"fabric_rate\": {}}}", type == converter_type_e::adc ? "adc" : "dac", tile, block, words);
          }
          else
          {
            std::println("{}", words);
          }
        }
      }
      else if (dc_p.is_subcommand_used("nyquist"))
      {
        argparse::ArgumentParser* active = dc_p.at<argparse::ArgumentParser>("nyquist").is_subcommand_used("get") ? nyq_get_p : nyq_set_p;
        converter_type_e type = type_of(*active);
        unsigned tile = active->get<unsigned>("tile");
        unsigned block = active->get<unsigned>("block");
        if (active == nyq_set_p)
        {
          rc.set_nyquist_zone(type, tile, block, active->get<std::string>("zone"));
        }
        else
        {
          std::string z = rc.get_nyquist_zone(type, tile, block);
          if (json_output)
          {
            std::println("{{\"type\": \"{}\", \"tile\": {}, \"block\": {}, \"nyquist_zone\": \"{}\"}}", type == converter_type_e::adc ? "adc" : "dac", tile, block, json_escape(z));
          }
          else
          {
            std::println("{}", z);
          }
        }
      }
      else if (dc_p.is_subcommand_used("qmc"))
      {
        argparse::ArgumentParser* active = dc_p.at<argparse::ArgumentParser>("qmc").is_subcommand_used("get") ? qmc_get_p : qmc_set_p;
        converter_type_e type = type_of(*active);
        unsigned tile = active->get<unsigned>("tile");
        unsigned block = active->get<unsigned>("block");
        if (active == qmc_set_p)
        {
          rc.set_qmc(type, tile, block, active->get<unsigned>("gain_enable") != 0, active->get<double>("gain"), active->get<unsigned>("phase_enable") != 0, active->get<double>("phase"), active->get<double>("offset"));
        }
        else
        {
          auto q = rc.get_qmc(type, tile, block);
          if (json_output)
          {
            std::println("{{\n  \"type\": \"{}\",\n  \"tile\": {},\n  \"block\": {},\n  \"gain_enable\": {},\n  \"gain_factor\": {:.6f},\n  \"phase_enable\": {},\n  \"phase_factor\": {:.6f},\n  \"offset_factor\": {:.6f}\n}}",
                         type == converter_type_e::adc ? "adc" : "dac",
                         tile, block,
                         q.gain_enable ? "true" : "false", q.gain_factor,
                         q.phase_enable ? "true" : "false", q.phase_factor,
                         q.offset_factor);
          }
          else
          {
            const char* type_str = (type == converter_type_e::adc) ? "ADC" : "DAC";
            std::println("{}QMC Configuration ({} Tile {} Block {}):{}", clr.bold_cyan(), type_str, tile, block, clr.reset());
            std::println("  Gain Correction:  {}{}{} ({:.6f})", q.gain_enable ? clr.bold_green() : clr.dim(), q.gain_enable ? "enabled" : "disabled", clr.reset(), q.gain_factor);
            std::println("  Phase Correction: {}{}{} ({:.6f})", q.phase_enable ? clr.bold_green() : clr.dim(), q.phase_enable ? "enabled" : "disabled", clr.reset(), q.phase_factor);
            std::println("  Offset Factor:    {}{}{}", clr.white(), q.offset_factor, clr.reset());
          }
        }
      }
      else if (dc_p.is_subcommand_used("coarse-delay"))
      {
        argparse::ArgumentParser* active = dc_p.at<argparse::ArgumentParser>("coarse-delay").is_subcommand_used("get") ? cdelay_get_p : cdelay_set_p;
        converter_type_e type = type_of(*active);
        unsigned tile = active->get<unsigned>("tile");
        unsigned block = active->get<unsigned>("block");
        if (active == cdelay_set_p)
        {
          rc.set_coarse_delay(type, tile, block, active->get<unsigned>("delay"));
        }
        else
        {
          unsigned delay = rc.get_coarse_delay(type, tile, block);
          if (json_output)
          {
            std::println("{{\"type\": \"{}\", \"tile\": {}, \"block\": {}, \"coarse_delay\": {}}}", type == converter_type_e::adc ? "adc" : "dac", tile, block, delay);
          }
          else
          {
            std::println("{}", delay);
          }
        }
      }
      else if (dc_p.is_subcommand_used("calibration-mode"))
      {
        argparse::ArgumentParser* active = dc_p.at<argparse::ArgumentParser>("calibration-mode").is_subcommand_used("get") ? calmode_get_p : calmode_set_p;
        unsigned tile = active->get<unsigned>("tile");
        unsigned block = active->get<unsigned>("block");
        if (active == calmode_set_p)
        {
          rc.set_calibration_mode(tile, block, active->get<unsigned>("mode"));
        }
        else
        {
          unsigned mode = rc.get_calibration_mode(tile, block);
          if (json_output)
          {
            std::println("{{\"tile\": {}, \"block\": {}, \"calibration_mode\": {}}}", tile, block, mode);
          }
          else
          {
            std::println("{}", mode);
          }
        }
      }
      else if (dc_p.is_subcommand_used("inv-sinc"))
      {
        argparse::ArgumentParser* active = dc_p.at<argparse::ArgumentParser>("inv-sinc").is_subcommand_used("get") ? invsinc_get_p : invsinc_set_p;
        unsigned tile = active->get<unsigned>("tile");
        unsigned block = active->get<unsigned>("block");
        if (active == invsinc_set_p)
        {
          rc.set_inv_sinc(tile, block, active->get<unsigned>("mode"));
        }
        else
        {
          unsigned mode = rc.get_inv_sinc(tile, block);
          if (json_output)
          {
            std::println("{{\"tile\": {}, \"block\": {}, \"inv_sinc\": {}}}", tile, block, mode);
          }
          else
          {
            std::println("{}", mode);
          }
        }
      }
      else if (dc_p.is_subcommand_used("threshold"))
      {
        argparse::ArgumentParser* active = dc_p.at<argparse::ArgumentParser>("threshold").is_subcommand_used("get") ? thresh_get_p : thresh_set_p;
        unsigned tile = active->get<unsigned>("tile");
        unsigned block = active->get<unsigned>("block");
        unsigned index = active->get<unsigned>("index");
        if (active == thresh_set_p)
        {
          rc.set_threshold(tile, block, index, active->get<unsigned>("under"), active->get<unsigned>("over"));
        }
        else
        {
          auto t = rc.get_threshold(tile, block, index);
          if (json_output)
          {
            std::println("{{\n  \"tile\": {},\n  \"block\": {},\n  \"threshold_index\": {},\n  \"under\": {},\n  \"over\": {}\n}}", tile, block, index, t.under_val, t.over_val);
          }
          else
          {
            std::println("{}Threshold Detector {} (ADC Tile {} Block {}):{}", clr.bold_cyan(), index, tile, block, clr.reset());
            std::println("  Under Threshold: {}{}{}", clr.white(), t.under_val, clr.reset());
            std::println("  Over Threshold:  {}{}{}", clr.white(), t.over_val, clr.reset());
          }
        }
      }
      else if (dc_p.is_subcommand_used("decoder-mode"))
      {
        argparse::ArgumentParser* active = dc_p.at<argparse::ArgumentParser>("decoder-mode").is_subcommand_used("get") ? decoder_get_p : decoder_set_p;
        unsigned tile = active->get<unsigned>("tile");
        unsigned block = active->get<unsigned>("block");
        if (active == decoder_set_p)
        {
          rc.set_decoder_mode(tile, block, active->get<unsigned>("mode"));
        }
        else
        {
          unsigned mode = rc.get_decoder_mode(tile, block);
          if (json_output)
          {
            std::println("{{\"tile\": {}, \"block\": {}, \"decoder_mode\": {}}}", tile, block, mode);
          }
          else
          {
            std::println("{}", mode);
          }
        }
      }
      else if (dc_p.is_subcommand_used("output-current"))
      {
        argparse::ArgumentParser* active = dc_p.at<argparse::ArgumentParser>("output-current").is_subcommand_used("get") ? outcurr_get_p : outcurr_set_p;
        unsigned tile = active->get<unsigned>("tile");
        unsigned block = active->get<unsigned>("block");
        if (active == outcurr_set_p)
        {
          rc.set_output_current(tile, block, active->get<unsigned>("microamps"));
        }
        else
        {
          unsigned uA = rc.get_output_current(tile, block);
          if (json_output)
          {
            std::println("{{\"tile\": {}, \"block\": {}, \"output_current_ua\": {}}}", tile, block, uA);
          }
          else
          {
            std::println("{}", uA);
          }
        }
      }
      else if (dc_p.is_subcommand_used("mts"))
      {
        if (mts_p.is_subcommand_used("sync"))
        {
          converter_type_e type = type_of(mts_sync_p);
          unsigned mask = mts_sync_p.get<unsigned>("tiles_mask_hex");
          unsigned ref_tile = mts_sync_p.get<unsigned>("ref_tile");
          auto result = rc.run_mts(type, mask, ref_tile);
          print_mts_result(result, mask, json_output, clr);
          if (not result.ok)
          {
            return 1;
          }
        }
        else if (mts_p.is_subcommand_used("enabled"))
        {
          converter_type_e type = type_of(mts_enabled_p);
          bool en = rc.get_mts_enabled(type, mts_enabled_p.get<unsigned>("tile"));
          if (json_output)
          {
            std::println("{{\"type\": \"{}\", \"tile\": {}, \"mts_enabled\": {}}}", type == converter_type_e::adc ? "adc" : "dac", mts_enabled_p.get<unsigned>("tile"), en ? "true" : "false");
          }
          else
          {
            std::println("{}", en ? 1 : 0);
          }
        }
        else
        {
          fail("mts requires a command: 'sync' or 'enabled'");
        }
      }
      else
      {
        fail("dc requires a command -- see 'rfcli dc --help'");
      }
    }
    else
    {
      std::print("{}", program.help().str());
      return 1;
    }
  }
  catch (const rfcli::rfclk_error_t& e)
  {
    std::println(stderr, "error: {}", e.what());
    return 1;
  }
  catch (const rfcli::rfdc_error_t& e)
  {
    std::println(stderr, "error: {}", e.what());
    return 1;
  }
  catch (const std::exception& e)
  {
    std::println(stderr, "error: {}", e.what());
    return 1;
  }

  return 0;
}
