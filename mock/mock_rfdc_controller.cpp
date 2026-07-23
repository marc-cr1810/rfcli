#include "rfcli/rfdc_controller.hpp"

#include <array>
#include <format>
#include <print>
#include <string>
#include <utility>

namespace rfcli
{

namespace
{

struct channel_state_t
{
  bool enabled = false;
  double freq_mhz = 0.0;
  double phase_deg = 0.0;
  unsigned decim_interp = 1;
  std::string nyquist_zone = "odd";
  bool qmc_gain_enable = false;
  double qmc_gain_factor = 0.0;
  bool qmc_phase_enable = false;
  double qmc_phase_factor = 0.0;
  double qmc_offset_factor = 0.0;
  unsigned coarse_delay = 0;
  unsigned calibration_mode = 0;
  unsigned inv_sinc = 0;
  unsigned threshold_under[2] = {0, 0};
  unsigned threshold_over[2] = {0, 0};
  unsigned decoder_mode = 1;
  unsigned output_current = 20000;
  unsigned fabric_rate = 8;
};

struct tile_state_t
{
  bool started = false;
  bool fifo_enabled = false;
  unsigned fab_clk_div = 1;
  bool use_internal_pll = true;
  double ref_clk_freq_mhz = 245.76;
  double sample_rate_mhz = 2949.12;
  bool mts_enabled = false;
};

auto type_idx(converter_type_e t) -> unsigned
{
  return std::to_underlying(t);
}

auto validate_factor(unsigned factor) -> void
{
  static const unsigned valid[] = {0, 1, 2, 3, 4, 5, 6, 8, 10, 12, 16, 20, 24, 40};
  for (unsigned v : valid)
  {
    if (v == factor)
    {
      return;
    }
  }
  throw rfdc_error_t("unsupported factor " + std::to_string(factor) +
                     " (expected 0 [off], or one of 1/2/3/4/5/6/8/10/12/16/20/24/40)");
}

auto validate_fab_div(unsigned divisor) -> void
{
  if (divisor != 1 and divisor != 2 and divisor != 4 and divisor != 8 and divisor != 16)
  {
    throw rfdc_error_t("fabric clock divisor must be one of 1/2/4/8/16, got " + std::to_string(divisor));
  }
}

} // namespace

struct rfdc_controller_t::impl_t
{
  std::array<std::array<std::array<channel_state_t, 4>, 4>, 2> channels{};
  std::array<std::array<tile_state_t, 4>, 2> tiles{};

  impl_t()
  {
    for (auto& type_arr : channels)
    {
      for (auto& tile_arr : type_arr)
      {
        tile_arr[0].enabled = true;
        tile_arr[1].enabled = true;
      }
    }
  }
};

rfdc_controller_t::rfdc_controller_t(unsigned device_id)
  : m_impl(std::make_unique<impl_t>())
{
  std::println(stderr, "[mock xrfdc] init (device_id={}, ignored by the mock backend)", device_id);
}

rfdc_controller_t::~rfdc_controller_t() = default;
rfdc_controller_t::rfdc_controller_t(rfdc_controller_t&&) noexcept = default;
auto rfdc_controller_t::operator=(rfdc_controller_t&&) noexcept -> rfdc_controller_t& = default;

// --- Channels & basic data path ---

auto rfdc_controller_t::channel_enabled(converter_type_e type, unsigned tile, unsigned block) -> bool
{
  return m_impl->channels[type_idx(type)][tile][block].enabled;
}

auto rfdc_controller_t::list_channels() -> std::vector<channel_info_t>
{
  std::vector<channel_info_t> out;
  for (converter_type_e type : {converter_type_e::adc, converter_type_e::dac})
  {
    for (unsigned tile = 0; tile < 4; ++tile)
    {
      for (unsigned block = 0; block < 4; ++block)
      {
        out.push_back({type, tile, block, channel_enabled(type, tile, block)});
      }
    }
  }
  return out;
}

auto rfdc_controller_t::get_mixer(converter_type_e type, unsigned tile, unsigned block) -> mixer_info_t
{
  const auto& c = m_impl->channels[type_idx(type)][tile][block];
  return {c.freq_mhz, c.phase_deg, "fine", type == converter_type_e::adc ? "r2c" : "c2r", "n/a (mock)"};
}

auto rfdc_controller_t::set_nco_freq_mhz(converter_type_e type, unsigned tile, unsigned block, double freq_mhz) -> void
{
  m_impl->channels[type_idx(type)][tile][block].freq_mhz = freq_mhz;
  std::println(stderr, "[mock xrfdc] set {} tile{} block{} NCO = {:.4f} MHz", type == converter_type_e::adc ? "adc" : "dac", tile, block, freq_mhz);
}

auto rfdc_controller_t::get_decimation(unsigned tile, unsigned block) -> unsigned
{
  return m_impl->channels[type_idx(converter_type_e::adc)][tile][block].decim_interp;
}

auto rfdc_controller_t::set_decimation(unsigned tile, unsigned block, unsigned factor) -> void
{
  validate_factor(factor);
  m_impl->channels[type_idx(converter_type_e::adc)][tile][block].decim_interp = factor;
}

auto rfdc_controller_t::get_interpolation(unsigned tile, unsigned block) -> unsigned
{
  return m_impl->channels[type_idx(converter_type_e::dac)][tile][block].decim_interp;
}

auto rfdc_controller_t::set_interpolation(unsigned tile, unsigned block, unsigned factor) -> void
{
  validate_factor(factor);
  m_impl->channels[type_idx(converter_type_e::dac)][tile][block].decim_interp = factor;
}

auto rfdc_controller_t::get_block_status(converter_type_e type, unsigned tile, unsigned block) -> block_status_t
{
  bool enabled = channel_enabled(type, tile, block);
  return {enabled, enabled, false};
}

// --- Tile lifecycle ---

namespace
{

void for_each_target_tile(int tile, void (*fn)(tile_state_t&), std::array<tile_state_t, 4>& tiles)
{
  if (tile < 0)
  {
    for (auto& t : tiles)
    {
      fn(t);
    }
  }
  else
  {
    fn(tiles.at(static_cast<std::size_t>(tile)));
  }
}

} // namespace

auto rfdc_controller_t::tile_startup(converter_type_e type, int tile) -> void
{
  auto& tiles = m_impl->tiles[type_idx(type)];
  for_each_target_tile(tile, [](tile_state_t& t) { t.started = true; }, tiles);
}

auto rfdc_controller_t::tile_shutdown(converter_type_e type, int tile) -> void
{
  auto& tiles = m_impl->tiles[type_idx(type)];
  for_each_target_tile(tile, [](tile_state_t& t) { t.started = false; }, tiles);
}

auto rfdc_controller_t::tile_reset(converter_type_e type, int tile) -> void
{
  auto& tiles = m_impl->tiles[type_idx(type)];
  for_each_target_tile(tile, [](tile_state_t& t) { t.started = false; }, tiles);
}

auto rfdc_controller_t::get_tile_status() -> std::vector<tile_status_info_t>
{
  std::vector<tile_status_info_t> out;
  for (converter_type_e type : {converter_type_e::adc, converter_type_e::dac})
  {
    for (unsigned tile = 0; tile < 4; ++tile)
    {
      const auto& t = m_impl->tiles[type_idx(type)][tile];
      unsigned mask = 0;
      for (unsigned block = 0; block < 4; ++block)
      {
        if (channel_enabled(type, tile, block))
        {
          mask |= (1u << block);
        }
      }
      // TileState 15 (0xF) is "fully operational" on real hardware; mirror that
      // so a started tile passes the diagnostic tile-state check.
      out.push_back({type, tile, t.started, t.started ? 15u : 0u, mask, t.started ? 1u : 0u, t.started ? 1u : 0u});
    }
  }
  return out;
}

// --- Tile PLL ---

auto rfdc_controller_t::get_pll_status(converter_type_e type, unsigned tile) -> pll_status_t
{
  const auto& t = m_impl->tiles[type_idx(type)][tile];
  bool locked = t.use_internal_pll ? t.started : true;
  return {locked, t.use_internal_pll};
}

auto rfdc_controller_t::get_pll_config(converter_type_e type, unsigned tile) -> pll_config_t
{
  const auto& t = m_impl->tiles[type_idx(type)][tile];
  return {t.started, t.ref_clk_freq_mhz, t.sample_rate_mhz, 1, 1, 1};
}

auto rfdc_controller_t::configure_pll(converter_type_e type, unsigned tile, bool use_internal_pll, double ref_clk_freq_mhz, double sample_rate_mhz) -> void
{
  auto& t = m_impl->tiles[type_idx(type)][tile];
  t.use_internal_pll = use_internal_pll;
  t.ref_clk_freq_mhz = ref_clk_freq_mhz;
  t.sample_rate_mhz = sample_rate_mhz;
  std::println(stderr, "[mock xrfdc] configure {} tile{} pll: {} ref={:.4f} MHz rate={:.4f} MHz", type == converter_type_e::adc ? "adc" : "dac", tile, use_internal_pll ? "internal" : "external", ref_clk_freq_mhz, sample_rate_mhz);
}

// --- Calibration / signal-integrity ---

auto rfdc_controller_t::get_nyquist_zone(converter_type_e type, unsigned tile, unsigned block) -> std::string
{
  return m_impl->channels[type_idx(type)][tile][block].nyquist_zone;
}

auto rfdc_controller_t::set_nyquist_zone(converter_type_e type, unsigned tile, unsigned block, std::string_view zone) -> void
{
  if (zone != "odd" and zone != "even")
  {
    throw rfdc_error_t(std::format("nyquist zone must be 'odd' or 'even', got '{}'", zone));
  }
  m_impl->channels[type_idx(type)][tile][block].nyquist_zone = std::string(zone);
}

auto rfdc_controller_t::get_qmc(converter_type_e type, unsigned tile, unsigned block) -> qmc_settings_t
{
  const auto& c = m_impl->channels[type_idx(type)][tile][block];
  return {c.qmc_gain_enable, c.qmc_gain_factor, c.qmc_phase_enable, c.qmc_phase_factor, c.qmc_offset_factor};
}

auto rfdc_controller_t::set_qmc(converter_type_e type, unsigned tile, unsigned block, bool gain_enable, double gain_factor, bool phase_enable, double phase_factor, double offset_factor) -> void
{
  auto& c = m_impl->channels[type_idx(type)][tile][block];
  c.qmc_gain_enable = gain_enable;
  c.qmc_gain_factor = gain_factor;
  c.qmc_phase_enable = phase_enable;
  c.qmc_phase_factor = phase_factor;
  c.qmc_offset_factor = offset_factor;
}

auto rfdc_controller_t::get_coarse_delay(converter_type_e type, unsigned tile, unsigned block) -> unsigned
{
  return m_impl->channels[type_idx(type)][tile][block].coarse_delay;
}

auto rfdc_controller_t::set_coarse_delay(converter_type_e type, unsigned tile, unsigned block, unsigned delay) -> void
{
  m_impl->channels[type_idx(type)][tile][block].coarse_delay = delay;
}

auto rfdc_controller_t::get_calibration_mode(unsigned tile, unsigned block) -> unsigned
{
  return m_impl->channels[type_idx(converter_type_e::adc)][tile][block].calibration_mode;
}

auto rfdc_controller_t::set_calibration_mode(unsigned tile, unsigned block, unsigned mode) -> void
{
  if (mode != 0 and mode != 1 and mode != 2)
  {
    throw rfdc_error_t("calibration mode must be 0 (auto), 1, or 2");
  }
  m_impl->channels[type_idx(converter_type_e::adc)][tile][block].calibration_mode = mode;
}

auto rfdc_controller_t::get_inv_sinc(unsigned tile, unsigned block) -> unsigned
{
  return m_impl->channels[type_idx(converter_type_e::dac)][tile][block].inv_sinc;
}

auto rfdc_controller_t::set_inv_sinc(unsigned tile, unsigned block, unsigned mode) -> void
{
  m_impl->channels[type_idx(converter_type_e::dac)][tile][block].inv_sinc = mode;
}

auto rfdc_controller_t::get_threshold(unsigned tile, unsigned block, unsigned index) -> threshold_settings_t
{
  if (index > 1)
  {
    throw rfdc_error_t("threshold index must be 0 or 1");
  }
  const auto& c = m_impl->channels[type_idx(converter_type_e::adc)][tile][block];
  return {c.threshold_under[index], c.threshold_over[index]};
}

auto rfdc_controller_t::set_threshold(unsigned tile, unsigned block, unsigned index, unsigned under_val, unsigned over_val) -> void
{
  if (index > 1)
  {
    throw rfdc_error_t("threshold index must be 0 or 1");
  }
  auto& c = m_impl->channels[type_idx(converter_type_e::adc)][tile][block];
  c.threshold_under[index] = under_val;
  c.threshold_over[index] = over_val;
}

auto rfdc_controller_t::get_decoder_mode(unsigned tile, unsigned block) -> unsigned
{
  return m_impl->channels[type_idx(converter_type_e::dac)][tile][block].decoder_mode;
}

auto rfdc_controller_t::set_decoder_mode(unsigned tile, unsigned block, unsigned mode) -> void
{
  if (mode != 1 and mode != 2)
  {
    throw rfdc_error_t("decoder mode must be 1 (max-snr) or 2 (max-linearity)");
  }
  m_impl->channels[type_idx(converter_type_e::dac)][tile][block].decoder_mode = mode;
}

auto rfdc_controller_t::get_output_current(unsigned tile, unsigned block) -> unsigned
{
  return m_impl->channels[type_idx(converter_type_e::dac)][tile][block].output_current;
}

auto rfdc_controller_t::set_output_current(unsigned tile, unsigned block, unsigned microamps) -> void
{
  m_impl->channels[type_idx(converter_type_e::dac)][tile][block].output_current = microamps;
}

// --- Data path (settable) ---

auto rfdc_controller_t::get_fifo_enabled(converter_type_e type, unsigned tile) -> bool
{
  return m_impl->tiles[type_idx(type)][tile].fifo_enabled;
}

auto rfdc_controller_t::set_fifo_enabled(converter_type_e type, unsigned tile, bool enable) -> void
{
  m_impl->tiles[type_idx(type)][tile].fifo_enabled = enable;
}

auto rfdc_controller_t::get_fab_clk_div(converter_type_e type, unsigned tile) -> unsigned
{
  return m_impl->tiles[type_idx(type)][tile].fab_clk_div;
}

auto rfdc_controller_t::set_fab_clk_div(converter_type_e type, unsigned tile, unsigned divisor) -> void
{
  validate_fab_div(divisor);
  m_impl->tiles[type_idx(type)][tile].fab_clk_div = divisor;
}

auto rfdc_controller_t::get_fabric_rate(converter_type_e type, unsigned tile, unsigned block) -> unsigned
{
  return m_impl->channels[type_idx(type)][tile][block].fabric_rate;
}

auto rfdc_controller_t::set_fabric_rate(converter_type_e type, unsigned tile, unsigned block, unsigned words) -> void
{
  m_impl->channels[type_idx(type)][tile][block].fabric_rate = words;
}

// --- Multi-Tile Synchronization ---

auto rfdc_controller_t::run_mts(converter_type_e type, unsigned tiles_mask, unsigned ref_tile) -> mts_result_t
{
  (void)ref_tile;
  mts_result_t result{};
  if (tiles_mask == 0)
  {
    result.ok = false;
    result.raw_status = 1;
    result.flag_names.push_back("NOT_SUPPORTED");
    return result;
  }
  result.ok = true;
  result.raw_status = 0;
  for (unsigned i = 0; i < 4; ++i)
  {
    result.latency[i] = 0;
    result.offset[i] = 0;
    if ((tiles_mask >> i) & 1u)
    {
      m_impl->tiles[type_idx(type)][i].mts_enabled = true;
    }
  }
  std::println(stderr, "[mock xrfdc] mts sync {} tiles_mask={:#x} ref_tile={} -> OK", type == converter_type_e::adc ? "adc" : "dac", tiles_mask, ref_tile);
  return result;
}

auto rfdc_controller_t::get_mts_enabled(converter_type_e type, unsigned tile) -> bool
{
  return m_impl->tiles[type_idx(type)][tile].mts_enabled;
}

} // namespace rfcli
