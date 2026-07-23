#pragma once

#include "rfcli/clock_controller.hpp"
#include "rfcli/preset_table.hpp"
#include "rfcli/rfdc_controller.hpp"

#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace rfcli
{

struct hardware_config_t
{
  std::optional<unsigned> gpio;
  std::optional<unsigned> device_id;
};

struct json_preset_config_t
{
  std::optional<std::string> description;
  unsigned lmk_index = 0;
  unsigned lmx1_index = 0;
  unsigned lmx2_index = 0;
};

struct clock_config_t
{
  std::optional<std::string> default_preset;
  std::map<std::string, json_preset_config_t> presets;
};

struct block_config_t
{
  std::optional<std::string> description;
  std::optional<std::string> _comment;
  unsigned block = 0;
  std::optional<double> nco_freq_mhz;
  std::optional<unsigned> decimation;
  std::optional<unsigned> interpolation;
  std::optional<std::string> nyquist_zone;
  std::optional<unsigned> inv_sinc;
};

struct tile_pll_config_t
{
  std::string source; // "internal" or "external"
  double ref_clk_mhz = 0.0;
  double sample_rate_mhz = 0.0;
};

struct tile_config_t
{
  std::optional<std::string> description;
  std::optional<std::string> _comment;
  std::string type; // "adc" or "dac"
  unsigned tile = 0;
  std::optional<tile_pll_config_t> pll;
  std::vector<block_config_t> blocks;
};

struct mts_config_t
{
  std::optional<unsigned> adc_mask;
  std::optional<unsigned> adc_ref_tile;
  std::optional<unsigned> dac_mask;
  std::optional<unsigned> dac_ref_tile;
};

struct dc_config_t
{
  std::vector<tile_config_t> tiles;
  std::optional<mts_config_t> mts;
};

struct app_config_t
{
  std::optional<hardware_config_t> hardware;
  std::optional<clock_config_t> clock;
  std::optional<dc_config_t> dc;
};

// A loaded configuration together with the file it came from. An empty
// source_path means no config file was found and defaults are in effect.
struct loaded_config_t
{
  app_config_t config;
  std::filesystem::path source_path;
};

// Loads configuration from a specific JSON file path.
auto load_config_file(const std::filesystem::path& path) -> std::expected<app_config_t, std::string>;

// Resolves and loads configuration according to search hierarchy:
// explicit_path -> RFCLI_CONFIG env -> ./rfcli.json -> ~/.config/rfcli/config.json -> /etc/rfcli/config.json
auto load_default_config(const std::optional<std::string>& explicit_path = std::nullopt) -> std::expected<loaded_config_t, std::string>;

// Applies configuration settings to the provided controllers.
auto apply_config(const app_config_t& cfg, clock_controller_t* cc = nullptr, rfdc_controller_t* rc = nullptr, bool apply_clocks = true, bool apply_dc = true) -> void;

} // namespace rfcli
