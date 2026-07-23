#pragma once

#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace rfcli
{

enum class converter_type_e
{
  adc,
  dac
};

struct channel_info_t
{
  converter_type_e type;
  unsigned tile;
  unsigned block;
  bool enabled;
};

struct mixer_info_t
{
  double freq_mhz;
  double phase_offset_deg;
  std::string mixer_type;
  std::string mixer_mode;
  std::string coarse_mix;
};

struct block_status_t
{
  bool data_path_clocks_ok;
  bool fifo_enabled;
  bool fifo_flags_asserted;
};

struct tile_status_info_t
{
  converter_type_e type;
  unsigned tile;
  bool enabled;
  unsigned tile_state;
  unsigned block_status_mask;
  unsigned power_up_state;
  unsigned pll_state;
};

struct pll_status_t
{
  bool locked;
  bool using_internal_pll;
};

struct pll_config_t
{
  bool enabled;
  double ref_clk_freq_mhz;
  double sample_rate_mhz;
  unsigned ref_clk_divider;
  unsigned feedback_divider;
  unsigned output_divider;
};

struct qmc_settings_t
{
  bool gain_enable;
  double gain_factor;
  bool phase_enable;
  double phase_factor;
  double offset_factor;
};

struct threshold_settings_t
{
  unsigned under_val;
  unsigned over_val;
};

struct mts_result_t
{
  bool ok;
  unsigned raw_status;
  std::vector<std::string> flag_names;
  int latency[4];
  int offset[4];
};

struct rfdc_error_t : std::runtime_error
{
  explicit rfdc_error_t(const std::string& what) : std::runtime_error(what)
  {
  }
};

class rfdc_controller_t
{
public:
  // Functions
  explicit rfdc_controller_t(unsigned device_id = 0);
  ~rfdc_controller_t();

  rfdc_controller_t(rfdc_controller_t&&) noexcept;
  auto operator=(rfdc_controller_t&&) noexcept -> rfdc_controller_t&;

  rfdc_controller_t(const rfdc_controller_t&) = delete;
  auto operator=(const rfdc_controller_t&) -> rfdc_controller_t& = delete;

  // Channels & basic data path
  auto list_channels() -> std::vector<channel_info_t>;
  auto channel_enabled(converter_type_e type, unsigned tile, unsigned block) -> bool;

  auto get_mixer(converter_type_e type, unsigned tile, unsigned block) -> mixer_info_t;
  auto set_nco_freq_mhz(converter_type_e type, unsigned tile, unsigned block, double freq_mhz) -> void;

  auto get_decimation(unsigned tile, unsigned block) -> unsigned;
  auto set_decimation(unsigned tile, unsigned block, unsigned factor) -> void;
  auto get_interpolation(unsigned tile, unsigned block) -> unsigned;
  auto set_interpolation(unsigned tile, unsigned block, unsigned factor) -> void;

  auto get_block_status(converter_type_e type, unsigned tile, unsigned block) -> block_status_t;

  // Tile lifecycle
  auto tile_startup(converter_type_e type, int tile) -> void;
  auto tile_shutdown(converter_type_e type, int tile) -> void;
  auto tile_reset(converter_type_e type, int tile) -> void;

  auto get_tile_status() -> std::vector<tile_status_info_t>;

  // Tile PLL
  auto get_pll_status(converter_type_e type, unsigned tile) -> pll_status_t;
  auto get_pll_config(converter_type_e type, unsigned tile) -> pll_config_t;
  auto configure_pll(converter_type_e type, unsigned tile, bool use_internal_pll, double ref_clk_freq_mhz, double sample_rate_mhz) -> void;

  // Calibration / signal-integrity
  auto get_nyquist_zone(converter_type_e type, unsigned tile, unsigned block) -> std::string;
  auto set_nyquist_zone(converter_type_e type, unsigned tile, unsigned block, std::string_view zone) -> void;

  auto get_qmc(converter_type_e type, unsigned tile, unsigned block) -> qmc_settings_t;
  auto set_qmc(converter_type_e type, unsigned tile, unsigned block, bool gain_enable, double gain_factor, bool phase_enable, double phase_factor, double offset_factor) -> void;

  auto get_coarse_delay(converter_type_e type, unsigned tile, unsigned block) -> unsigned;
  auto set_coarse_delay(converter_type_e type, unsigned tile, unsigned block, unsigned delay) -> void;

  auto get_calibration_mode(unsigned tile, unsigned block) -> unsigned;
  auto set_calibration_mode(unsigned tile, unsigned block, unsigned mode) -> void;

  auto get_inv_sinc(unsigned tile, unsigned block) -> unsigned;
  auto set_inv_sinc(unsigned tile, unsigned block, unsigned mode) -> void;

  auto get_threshold(unsigned tile, unsigned block, unsigned index) -> threshold_settings_t;
  auto set_threshold(unsigned tile, unsigned block, unsigned index, unsigned under_val, unsigned over_val) -> void;

  auto get_decoder_mode(unsigned tile, unsigned block) -> unsigned;
  auto set_decoder_mode(unsigned tile, unsigned block, unsigned mode) -> void;

  auto get_output_current(unsigned tile, unsigned block) -> unsigned;
  auto set_output_current(unsigned tile, unsigned block, unsigned microamps) -> void;

  // Data path (settable)
  auto get_fifo_enabled(converter_type_e type, unsigned tile) -> bool;
  auto set_fifo_enabled(converter_type_e type, unsigned tile, bool enable) -> void;

  auto get_fab_clk_div(converter_type_e type, unsigned tile) -> unsigned;
  auto set_fab_clk_div(converter_type_e type, unsigned tile, unsigned divisor) -> void;

  auto get_fabric_rate(converter_type_e type, unsigned tile, unsigned block) -> unsigned;
  auto set_fabric_rate(converter_type_e type, unsigned tile, unsigned block, unsigned words) -> void;

  // Multi-Tile Synchronization
  auto run_mts(converter_type_e type, unsigned tiles_mask, unsigned ref_tile) -> mts_result_t;
  auto get_mts_enabled(converter_type_e type, unsigned tile) -> bool;

private:
  // Structs
  struct impl_t;

  // Variables
  std::unique_ptr<impl_t> m_impl;
};

} // namespace rfcli
