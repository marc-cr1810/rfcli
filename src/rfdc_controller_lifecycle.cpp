#include "rfdc_controller_impl.hpp"

namespace rfcli
{
using namespace detail;

auto rfdc_controller_t::tile_startup(converter_type_e type, int tile) -> void
{
  if (XRFdc_StartUp(&m_impl->inst, type_to_xrfdc(type), tile) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_StartUp failed");
  }
}

auto rfdc_controller_t::tile_shutdown(converter_type_e type, int tile) -> void
{
  if (XRFdc_Shutdown(&m_impl->inst, type_to_xrfdc(type), tile) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_Shutdown failed");
  }
}

auto rfdc_controller_t::tile_reset(converter_type_e type, int tile) -> void
{
  if (XRFdc_Reset(&m_impl->inst, type_to_xrfdc(type), tile) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_Reset failed");
  }
}

auto rfdc_controller_t::get_tile_status() -> std::vector<tile_status_info_t>
{
  XRFdc_IPStatus ip_status{};
  if (XRFdc_GetIPStatus(&m_impl->inst, &ip_status) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetIPStatus failed");
  }

  std::vector<tile_status_info_t> out;
  for (unsigned tile = 0; tile < 4; ++tile)
  {
    const XRFdc_TileStatus& adc = ip_status.ADCTileStatus[tile];
    out.push_back({converter_type_e::adc, tile, adc.IsEnabled != 0, adc.TileState, adc.BlockStatusMask, adc.PowerUpState, adc.PLLState});
  }
  for (unsigned tile = 0; tile < 4; ++tile)
  {
    const XRFdc_TileStatus& dac = ip_status.DACTileStatus[tile];
    out.push_back({converter_type_e::dac, tile, dac.IsEnabled != 0, dac.TileState, dac.BlockStatusMask, dac.PowerUpState, dac.PLLState});
  }
  return out;
}

auto rfdc_controller_t::get_pll_status(converter_type_e type, unsigned tile) -> pll_status_t
{
  u32 clock_source = 0;
  if (XRFdc_GetClockSource(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), &clock_source) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetClockSource failed");
  }
  u32 lock_status = 0;
  if (XRFdc_GetPLLLockStatus(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), &lock_status) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetPLLLockStatus failed");
  }
  pll_status_t out;
  out.using_internal_pll = (clock_source == XRFDC_INTERNAL_PLL_CLK);
  out.locked = (lock_status == XRFDC_PLL_LOCKED);
  return out;
}

auto rfdc_controller_t::get_pll_config(converter_type_e type, unsigned tile) -> pll_config_t
{
  XRFdc_PLL_Settings settings{};
  if (XRFdc_GetPLLConfig(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), &settings) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetPLLConfig failed");
  }
  pll_config_t out;
  out.enabled = settings.Enabled != 0;
  out.ref_clk_freq_mhz = settings.RefClkFreq;
  out.sample_rate_mhz = settings.SampleRate;
  out.ref_clk_divider = settings.RefClkDivider;
  out.feedback_divider = settings.FeedbackDivider;
  out.output_divider = settings.OutputDivider;
  return out;
}

auto rfdc_controller_t::configure_pll(converter_type_e type, unsigned tile, bool use_internal_pll, double ref_clk_freq_mhz, double sample_rate_mhz) -> void
{
  u8 source = use_internal_pll ? XRFDC_INTERNAL_PLL_CLK : XRFDC_EXTERNAL_CLK;
  if (XRFdc_DynamicPLLConfig(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), source, ref_clk_freq_mhz, sample_rate_mhz) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_DynamicPLLConfig failed - check ref_clk_freq_mhz/sample_rate_mhz are within the tile's valid VCO range (see PG269)");
  }
}

} // namespace rfcli
