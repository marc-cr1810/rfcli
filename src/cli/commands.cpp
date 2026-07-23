#include "rfcli/cli/commands.hpp"

#include "rfcli/cli/args.hpp"
#include "rfcli/cli/diagnostics.hpp"
#include "rfcli/cli/json_out.hpp"
#include "rfcli/cli/render.hpp"
#include "rfcli/clock_controller.hpp"
#include "rfcli/preset_table.hpp"
#include "rfcli/rfdc_controller.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <functional>
#include <print>
#include <ranges>
#include <string>
#include <thread>
#include <vector>

namespace rfcli::cli
{

namespace
{

using chip_e = rfcli::chip_e;
using clock_controller_t = rfcli::clock_controller_t;
using converter_type_e = rfcli::converter_type_e;
using rfdc_controller_t = rfcli::rfdc_controller_t;

// Resolves the GPIO id from --gpio, then config, failing if neither supplies it.
auto resolve_gpio(const cli_parsers_t& parsers, const app_config_t& cfg) -> unsigned
{
  if (parsers.clock_p->is_used("--gpio"))
  {
    return parsers.clock_p->get<unsigned>("--gpio");
  }
  if (cfg.hardware and cfg.hardware->gpio)
  {
    return *cfg.hardware->gpio;
  }
  fail("missing required --gpio option (or 'hardware.gpio' in config file)");
}

// Resolves the RFdc device id from --device-id, then config, defaulting to 0.
auto resolve_device_id(const cli_parsers_t& parsers, const app_config_t& cfg) -> unsigned
{
  if (parsers.dc_p->is_used("--device-id"))
  {
    return parsers.dc_p->get<unsigned>("--device-id");
  }
  if (cfg.hardware and cfg.hardware->device_id)
  {
    return *cfg.hardware->device_id;
  }
  return 0u;
}

auto type_of(argparse::ArgumentParser& p) -> converter_type_e
{
  return p.get<std::string>("type") == "adc" ? converter_type_e::adc : converter_type_e::dac;
}

// Selector shape of a get/set family: which of type/block it takes (tile is
// always present). This also drives the JSON object's key set.
enum class sel_e
{
  type_tile,
  type_tile_block,
  tile_block,
};

// A "scalar" get/set family: `get` prints one value (a bare token in text mode,
// or a flat JSON object), and `set` consumes one value. The value renderers
// return the value already formatted for the target: get_json returns a JSON
// token (a number, `true`/`false`, or a quoted string), get_text returns the
// plain-text form. `apply_set` reads the value argument(s) off the active
// parser and applies them.
struct scalar_family_t
{
  const char* name;     // subcommand name (hyphenated)
  const char* json_key; // JSON field key (underscored, may differ from name)
  sel_e sel;
  argparse::ArgumentParser* get_p;
  argparse::ArgumentParser* set_p;
  std::function<void(rfdc_controller_t&, converter_type_e, unsigned, unsigned, argparse::ArgumentParser&)> apply_set;
  std::function<std::string(rfdc_controller_t&, converter_type_e, unsigned, unsigned)> get_json;
  std::function<std::string(rfdc_controller_t&, converter_type_e, unsigned, unsigned)> get_text;
};

auto run_scalar_family(rfdc_controller_t& rc, argparse::ArgumentParser& dc_p, const scalar_family_t& f, bool json_output) -> void
{
  auto& fam = dc_p.at<argparse::ArgumentParser>(f.name);
  argparse::ArgumentParser* active = fam.is_subcommand_used("get") ? f.get_p : f.set_p;
  // type is unused for tile_block families; adc is a harmless placeholder.
  converter_type_e type = (f.sel == sel_e::tile_block) ? converter_type_e::adc : type_of(*active);
  unsigned tile = active->get<unsigned>("tile");
  unsigned block = (f.sel == sel_e::type_tile) ? 0u : active->get<unsigned>("block");

  if (active == f.set_p)
  {
    f.apply_set(rc, type, tile, block, *active);
    return;
  }

  if (json_output)
  {
    std::string val = f.get_json(rc, type, tile, block);
    const char* typestr = type == converter_type_e::adc ? "adc" : "dac";
    switch (f.sel)
    {
      case sel_e::type_tile:
        std::println("{{\"type\": \"{}\", \"tile\": {}, \"{}\": {}}}", typestr, tile, f.json_key, val);
        break;
      case sel_e::type_tile_block:
        std::println("{{\"type\": \"{}\", \"tile\": {}, \"block\": {}, \"{}\": {}}}", typestr, tile, block, f.json_key, val);
        break;
      case sel_e::tile_block:
        std::println("{{\"tile\": {}, \"block\": {}, \"{}\": {}}}", tile, block, f.json_key, val);
        break;
    }
  }
  else
  {
    std::println("{}", f.get_text(rc, type, tile, block));
  }
}

// If a scalar get/set subcommand is active under `dc`, handle it and return
// true; otherwise return false so the caller can try other branches.
auto try_scalar_family(rfdc_controller_t& rc, argparse::ArgumentParser& dc_p, const cli_parsers_t& parsers, bool json_output) -> bool
{
  auto u = [](unsigned v) { return std::to_string(v); };

  const scalar_family_t families[] = {
    {"fifo", "fifo_enabled", sel_e::type_tile, parsers.fifo_get_p, parsers.fifo_set_p,
     [](rfdc_controller_t& rc, converter_type_e type, unsigned tile, unsigned, argparse::ArgumentParser& a) { rc.set_fifo_enabled(type, tile, a.get<unsigned>("enable") != 0); },
     [](rfdc_controller_t& rc, converter_type_e type, unsigned tile, unsigned) -> std::string { return rc.get_fifo_enabled(type, tile) ? "true" : "false"; },
     [](rfdc_controller_t& rc, converter_type_e type, unsigned tile, unsigned) -> std::string { return rc.get_fifo_enabled(type, tile) ? "1" : "0"; }},

    {"fab-clk-div", "fab_clk_div", sel_e::type_tile, parsers.fabdiv_get_p, parsers.fabdiv_set_p,
     [](rfdc_controller_t& rc, converter_type_e type, unsigned tile, unsigned, argparse::ArgumentParser& a) { rc.set_fab_clk_div(type, tile, a.get<unsigned>("divisor")); },
     [u](rfdc_controller_t& rc, converter_type_e type, unsigned tile, unsigned) { return u(rc.get_fab_clk_div(type, tile)); },
     [u](rfdc_controller_t& rc, converter_type_e type, unsigned tile, unsigned) { return u(rc.get_fab_clk_div(type, tile)); }},

    {"fabric-rate", "fabric_rate", sel_e::type_tile_block, parsers.fabrate_get_p, parsers.fabrate_set_p,
     [](rfdc_controller_t& rc, converter_type_e type, unsigned tile, unsigned block, argparse::ArgumentParser& a) { rc.set_fabric_rate(type, tile, block, a.get<unsigned>("words")); },
     [u](rfdc_controller_t& rc, converter_type_e type, unsigned tile, unsigned block) { return u(rc.get_fabric_rate(type, tile, block)); },
     [u](rfdc_controller_t& rc, converter_type_e type, unsigned tile, unsigned block) { return u(rc.get_fabric_rate(type, tile, block)); }},

    {"nyquist", "nyquist_zone", sel_e::type_tile_block, parsers.nyq_get_p, parsers.nyq_set_p,
     [](rfdc_controller_t& rc, converter_type_e type, unsigned tile, unsigned block, argparse::ArgumentParser& a) { rc.set_nyquist_zone(type, tile, block, a.get<std::string>("zone")); },
     [](rfdc_controller_t& rc, converter_type_e type, unsigned tile, unsigned block) { return "\"" + json_escape(rc.get_nyquist_zone(type, tile, block)) + "\""; },
     [](rfdc_controller_t& rc, converter_type_e type, unsigned tile, unsigned block) { return rc.get_nyquist_zone(type, tile, block); }},

    {"coarse-delay", "coarse_delay", sel_e::type_tile_block, parsers.cdelay_get_p, parsers.cdelay_set_p,
     [](rfdc_controller_t& rc, converter_type_e type, unsigned tile, unsigned block, argparse::ArgumentParser& a) { rc.set_coarse_delay(type, tile, block, a.get<unsigned>("delay")); },
     [u](rfdc_controller_t& rc, converter_type_e type, unsigned tile, unsigned block) { return u(rc.get_coarse_delay(type, tile, block)); },
     [u](rfdc_controller_t& rc, converter_type_e type, unsigned tile, unsigned block) { return u(rc.get_coarse_delay(type, tile, block)); }},

    {"calibration-mode", "calibration_mode", sel_e::tile_block, parsers.calmode_get_p, parsers.calmode_set_p,
     [](rfdc_controller_t& rc, converter_type_e, unsigned tile, unsigned block, argparse::ArgumentParser& a) { rc.set_calibration_mode(tile, block, a.get<unsigned>("mode")); },
     [u](rfdc_controller_t& rc, converter_type_e, unsigned tile, unsigned block) { return u(rc.get_calibration_mode(tile, block)); },
     [u](rfdc_controller_t& rc, converter_type_e, unsigned tile, unsigned block) { return u(rc.get_calibration_mode(tile, block)); }},

    {"inv-sinc", "inv_sinc", sel_e::tile_block, parsers.invsinc_get_p, parsers.invsinc_set_p,
     [](rfdc_controller_t& rc, converter_type_e, unsigned tile, unsigned block, argparse::ArgumentParser& a) { rc.set_inv_sinc(tile, block, a.get<unsigned>("mode")); },
     [u](rfdc_controller_t& rc, converter_type_e, unsigned tile, unsigned block) { return u(rc.get_inv_sinc(tile, block)); },
     [u](rfdc_controller_t& rc, converter_type_e, unsigned tile, unsigned block) { return u(rc.get_inv_sinc(tile, block)); }},

    {"decoder-mode", "decoder_mode", sel_e::tile_block, parsers.decoder_get_p, parsers.decoder_set_p,
     [](rfdc_controller_t& rc, converter_type_e, unsigned tile, unsigned block, argparse::ArgumentParser& a) { rc.set_decoder_mode(tile, block, a.get<unsigned>("mode")); },
     [u](rfdc_controller_t& rc, converter_type_e, unsigned tile, unsigned block) { return u(rc.get_decoder_mode(tile, block)); },
     [u](rfdc_controller_t& rc, converter_type_e, unsigned tile, unsigned block) { return u(rc.get_decoder_mode(tile, block)); }},

    {"output-current", "output_current_ua", sel_e::tile_block, parsers.outcurr_get_p, parsers.outcurr_set_p,
     [](rfdc_controller_t& rc, converter_type_e, unsigned tile, unsigned block, argparse::ArgumentParser& a) { rc.set_output_current(tile, block, a.get<unsigned>("microamps")); },
     [u](rfdc_controller_t& rc, converter_type_e, unsigned tile, unsigned block) { return u(rc.get_output_current(tile, block)); },
     [u](rfdc_controller_t& rc, converter_type_e, unsigned tile, unsigned block) { return u(rc.get_output_current(tile, block)); }},
  };

  for (const auto& f : families)
  {
    if (dc_p.is_subcommand_used(f.name))
    {
      run_scalar_family(rc, dc_p, f, json_output);
      return true;
    }
  }
  return false;
}

} // namespace

auto cmd_check(const cli_parsers_t& parsers, const app_config_t& cfg, color_t clr, bool json_output) -> int
{
  // The top-level `check` has no --gpio/--device-id flags of its own (the
  // clock/dc subparsers are not active here), so resolve from config and
  // fall back to sensible defaults rather than failing.
  unsigned gpio = 481;
  if (cfg.hardware and cfg.hardware->gpio)
  {
    gpio = *cfg.hardware->gpio;
  }
  unsigned dev_id = resolve_device_id(parsers, cfg);
  return run_diagnostic_checks(clr, true, true, true, gpio, dev_id, nullptr, nullptr, json_output);
}

auto cmd_apply(const cli_parsers_t& parsers, const app_config_t& cfg, const std::string& resolved_config_path, bool json_output) -> int
{
  (void)json_output;
  unsigned gpio = resolve_gpio(parsers, cfg);
  unsigned dev_id = resolve_device_id(parsers, cfg);
  clock_controller_t cc(gpio);
  rfdc_controller_t rc(dev_id);
  rfcli::apply_config(cfg, &cc, &rc, true, true);
  std::println("successfully applied configuration from {}", resolved_config_path.empty() ? "(in-memory defaults)" : resolved_config_path.c_str());
  return 0;
}

auto cmd_config(const cli_parsers_t& parsers, const app_config_t& cfg, const std::string& resolved_config_path, color_t clr, bool json_output) -> int
{
  auto& config_p = *parsers.config_p;
  auto& config_show_p = *parsers.config_show_p;

  if (not config_p.is_subcommand_used("show"))
  {
    fail("config requires a subcommand: 'show'");
  }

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

auto cmd_clock(const cli_parsers_t& parsers, const app_config_t& cfg, const std::string& resolved_config_path, color_t clr, bool json_output) -> int
{
  auto& clock_p = *parsers.clock_p;
  auto& monitor_p = *parsers.monitor_p;
  auto& read_p = *parsers.read_p;
  auto& write_p = *parsers.write_p;
  auto& set_one_p = *parsers.set_one_p;
  auto& set_all_p = *parsers.set_all_p;
  auto& preset_p = *parsers.preset_p;
  auto& preset_list_p = *parsers.preset_list_p;
  auto& preset_apply_p = *parsers.preset_apply_p;

  unsigned gpio = resolve_gpio(parsers, cfg);
  clock_controller_t cc(gpio);

  if (clock_p.is_subcommand_used("check"))
  {
    return run_diagnostic_checks(clr, false, true, false, gpio, 0, &cc, nullptr, json_output);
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

  return 0;
}

auto cmd_dc(const cli_parsers_t& parsers, const app_config_t& cfg, const std::string& resolved_config_path, color_t clr, bool json_output) -> int
{
  auto& dc_p = *parsers.dc_p;
  auto& block_status_p = *parsers.block_status_p;
  auto& startup_p = *parsers.startup_p;
  auto& shutdown_p = *parsers.shutdown_p;
  auto& reset_p = *parsers.reset_p;
  auto* pll_get_p = parsers.pll_get_p;
  auto* pll_set_p = parsers.pll_set_p;
  auto* nco_get_p = parsers.nco_get_p;
  auto* nco_set_p = parsers.nco_set_p;
  auto* decim_get_p = parsers.decim_get_p;
  auto* decim_set_p = parsers.decim_set_p;
  auto* interp_get_p = parsers.interp_get_p;
  auto* interp_set_p = parsers.interp_set_p;
  auto* qmc_get_p = parsers.qmc_get_p;
  auto* qmc_set_p = parsers.qmc_set_p;
  auto* thresh_get_p = parsers.thresh_get_p;
  auto* thresh_set_p = parsers.thresh_set_p;
  auto& mts_p = *parsers.mts_p;
  auto& mts_sync_p = *parsers.mts_sync_p;
  auto& mts_enabled_p = *parsers.mts_enabled_p;

  unsigned dev_id = resolve_device_id(parsers, cfg);
  rfdc_controller_t rc(dev_id);

  if (dc_p.is_subcommand_used("check"))
  {
    return run_diagnostic_checks(clr, false, false, true, 0, dev_id, nullptr, &rc, json_output);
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
  else if (try_scalar_family(rc, dc_p, parsers, json_output))
  {
    // Handled by the table-driven scalar get/set dispatcher.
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

  return 0;
}

} // namespace rfcli::cli
