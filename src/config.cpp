#include "rfcli/config.hpp"

#include <cstdlib>
#include <expected>
#include <filesystem>
#include <fstream>
#include <print>
#include <rfl/json.hpp>
#include <sstream>
#include <stdexcept>

namespace rfcli
{

auto load_config_file(const std::string& path) -> std::expected<app_config_t, std::string>
{
  std::ifstream in(path);
  if (not in)
  {
    return std::unexpected("could not open config file: " + path);
  }

  std::stringstream buffer;
  buffer << in.rdbuf();
  std::string content = buffer.str();

  auto res = rfl::json::read<app_config_t>(content);
  if (not res)
  {
    return std::unexpected("JSON parse error in " + path + ": " + res.error().what());
  }

  return res.value();
}

auto load_default_config(const std::optional<std::string>& explicit_path, std::string* resolved_path) -> std::expected<app_config_t, std::string>
{
  if (explicit_path and not explicit_path->empty())
  {
    if (resolved_path)
    {
      *resolved_path = *explicit_path;
    }
    return load_config_file(*explicit_path);
  }

  if (const char* env_p = std::getenv("RFCLI_CONFIG"))
  {
    if (std::filesystem::exists(env_p))
    {
      if (resolved_path)
      {
        *resolved_path = env_p;
      }
      return load_config_file(env_p);
    }
  }

  if (std::filesystem::exists("rfcli.json"))
  {
    if (resolved_path)
    {
      *resolved_path = "rfcli.json";
    }
    return load_config_file("rfcli.json");
  }

  if (const char* home = std::getenv("HOME"))
  {
    std::string user_cfg = std::string(home) + "/.config/rfcli/config.json";
    if (std::filesystem::exists(user_cfg))
    {
      if (resolved_path)
      {
        *resolved_path = user_cfg;
      }
      return load_config_file(user_cfg);
    }
  }

  if (std::filesystem::exists("/etc/rfcli/config.json"))
  {
    if (resolved_path)
    {
      *resolved_path = "/etc/rfcli/config.json";
    }
    return load_config_file("/etc/rfcli/config.json");
  }

  if (resolved_path)
  {
    *resolved_path = "";
  }
  return app_config_t{};
}

auto apply_config(const app_config_t& cfg, clock_controller_t* cc, rfdc_controller_t* rc, bool apply_clocks, bool apply_dc) -> void
{
  if (apply_clocks and cc and cfg.clock)
  {
    if (cfg.clock->default_preset and not cfg.clock->default_preset->empty())
    {
      const auto& preset_name = *cfg.clock->default_preset;
      auto it = cfg.clock->presets.find(preset_name);
      if (it != cfg.clock->presets.end())
      {
        cc->set_all(it->second.lmk_index, it->second.lmx1_index, it->second.lmx2_index);
        std::println("applied clock preset '{}'", preset_name);
      }
      else
      {
        throw std::runtime_error("default_preset '" + preset_name + "' not found in clock.presets");
      }
    }
  }

  if (apply_dc and rc and cfg.dc)
  {
    for (const auto& t : cfg.dc->tiles)
    {
      converter_type_e type = (t.type == "adc") ? converter_type_e::adc : converter_type_e::dac;

      if (t.pll)
      {
        bool internal = (t.pll->source == "internal");
        rc->configure_pll(type, t.tile, internal, t.pll->ref_clk_mhz, t.pll->sample_rate_mhz);
      }

      for (const auto& b : t.blocks)
      {
        if (b.nco_freq_mhz)
        {
          rc->set_nco_freq_mhz(type, t.tile, b.block, *b.nco_freq_mhz);
        }
        if (b.decimation and type == converter_type_e::adc)
        {
          rc->set_decimation(t.tile, b.block, *b.decimation);
        }
        if (b.interpolation and type == converter_type_e::dac)
        {
          rc->set_interpolation(t.tile, b.block, *b.interpolation);
        }
        if (b.nyquist_zone)
        {
          rc->set_nyquist_zone(type, t.tile, b.block, *b.nyquist_zone);
        }
        if (b.inv_sinc and type == converter_type_e::dac)
        {
          rc->set_inv_sinc(t.tile, b.block, *b.inv_sinc);
        }
      }
    }

    if (cfg.dc->mts)
    {
      if (cfg.dc->mts->adc_mask and *cfg.dc->mts->adc_mask != 0)
      {
        unsigned ref_tile = cfg.dc->mts->adc_ref_tile.value_or(0);
        auto res = rc->run_mts(converter_type_e::adc, *cfg.dc->mts->adc_mask, ref_tile);
        std::println("ADC MTS sync: {}", res.ok ? "OK" : "FAILED");
      }
      if (cfg.dc->mts->dac_mask and *cfg.dc->mts->dac_mask != 0)
      {
        unsigned ref_tile = cfg.dc->mts->dac_ref_tile.value_or(0);
        auto res = rc->run_mts(converter_type_e::dac, *cfg.dc->mts->dac_mask, ref_tile);
        std::println("DAC MTS sync: {}", res.ok ? "OK" : "FAILED");
      }
    }
  }
}

} // namespace rfcli
