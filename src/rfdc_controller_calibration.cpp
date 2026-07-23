#include "rfdc_controller_impl.hpp"

namespace rfcli
{
using namespace detail;

namespace
{

auto nyquist_to_string(u32 zone) -> std::string
{
  if (zone == XRFDC_ODD_NYQUIST_ZONE)
  {
    return "odd";
  }
  if (zone == XRFDC_EVEN_NYQUIST_ZONE)
  {
    return "even";
  }
  return std::format("zone={}", zone);
}

auto nyquist_from_string(std::string_view zone) -> u32
{
  if (zone == "odd")
  {
    return XRFDC_ODD_NYQUIST_ZONE;
  }
  if (zone == "even")
  {
    return XRFDC_EVEN_NYQUIST_ZONE;
  }
  throw rfdc_error_t(std::format("nyquist zone must be 'odd' or 'even', got '{}'", zone));
}

} // namespace

auto rfdc_controller_t::get_nyquist_zone(converter_type_e type, unsigned tile, unsigned block) -> std::string
{
  u32 zone = 0;
  if (XRFdc_GetNyquistZone(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), static_cast<u32>(block), &zone) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetNyquistZone failed");
  }
  return nyquist_to_string(zone);
}

auto rfdc_controller_t::set_nyquist_zone(converter_type_e type, unsigned tile, unsigned block, std::string_view zone) -> void
{
  if (XRFdc_SetNyquistZone(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), static_cast<u32>(block), nyquist_from_string(zone)) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_SetNyquistZone failed");
  }
}

auto rfdc_controller_t::get_qmc(converter_type_e type, unsigned tile, unsigned block) -> qmc_settings_t
{
  XRFdc_QMC_Settings settings{};
  if (XRFdc_GetQMCSettings(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), static_cast<u32>(block), &settings) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetQMCSettings failed");
  }
  qmc_settings_t out;
  out.gain_enable = settings.EnableGain != 0;
  out.gain_factor = settings.GainCorrectionFactor;
  out.phase_enable = settings.EnablePhase != 0;
  out.phase_factor = settings.PhaseCorrectionFactor;
  out.offset_factor = settings.OffsetCorrectionFactor;
  return out;
}

auto rfdc_controller_t::set_qmc(converter_type_e type, unsigned tile, unsigned block, bool gain_enable, double gain_factor, bool phase_enable, double phase_factor, double offset_factor) -> void
{
  XRFdc_QMC_Settings settings{};
  if (XRFdc_GetQMCSettings(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), static_cast<u32>(block), &settings) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetQMCSettings failed (reading current settings before update)");
  }
  settings.EnableGain = gain_enable ? 1 : 0;
  settings.GainCorrectionFactor = gain_factor;
  settings.EnablePhase = phase_enable ? 1 : 0;
  settings.PhaseCorrectionFactor = phase_factor;
  settings.OffsetCorrectionFactor = static_cast<s32>(offset_factor);
  if (XRFdc_SetQMCSettings(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), static_cast<u32>(block), &settings) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_SetQMCSettings failed");
  }
}

auto rfdc_controller_t::get_coarse_delay(converter_type_e type, unsigned tile, unsigned block) -> unsigned
{
  XRFdc_CoarseDelay_Settings settings{};
  if (XRFdc_GetCoarseDelaySettings(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), static_cast<u32>(block), &settings) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetCoarseDelaySettings failed");
  }
  return settings.CoarseDelay;
}

auto rfdc_controller_t::set_coarse_delay(converter_type_e type, unsigned tile, unsigned block, unsigned delay) -> void
{
  XRFdc_CoarseDelay_Settings settings{};
  if (XRFdc_GetCoarseDelaySettings(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), static_cast<u32>(block), &settings) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetCoarseDelaySettings failed (reading current settings before update)");
  }
  settings.CoarseDelay = delay;
  if (XRFdc_SetCoarseDelaySettings(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), static_cast<u32>(block), &settings) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_SetCoarseDelaySettings failed");
  }
}

auto rfdc_controller_t::get_calibration_mode(unsigned tile, unsigned block) -> unsigned
{
  u8 mode = 0;
  if (XRFdc_GetCalibrationMode(&m_impl->inst, static_cast<u32>(tile), static_cast<u32>(block), &mode) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetCalibrationMode failed");
  }
  return mode;
}

auto rfdc_controller_t::set_calibration_mode(unsigned tile, unsigned block, unsigned mode) -> void
{
  if (mode != XRFDC_CALIB_MODE_AUTO and mode != XRFDC_CALIB_MODE1 and mode != XRFDC_CALIB_MODE2)
  {
    throw rfdc_error_t("calibration mode must be 0 (auto), 1, or 2");
  }
  if (XRFdc_SetCalibrationMode(&m_impl->inst, static_cast<u32>(tile), static_cast<u32>(block), static_cast<u8>(mode)) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_SetCalibrationMode failed");
  }
}

auto rfdc_controller_t::get_inv_sinc(unsigned tile, unsigned block) -> unsigned
{
  u16 mode = 0;
  if (XRFdc_GetInvSincFIR(&m_impl->inst, static_cast<u32>(tile), static_cast<u32>(block), &mode) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetInvSincFIR failed");
  }
  return mode;
}

auto rfdc_controller_t::set_inv_sinc(unsigned tile, unsigned block, unsigned mode) -> void
{
  if (XRFdc_SetInvSincFIR(&m_impl->inst, static_cast<u32>(tile), static_cast<u32>(block), static_cast<u16>(mode)) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_SetInvSincFIR failed");
  }
}

auto rfdc_controller_t::get_threshold(unsigned tile, unsigned block, unsigned index) -> threshold_settings_t
{
  if (index > 1)
  {
    throw rfdc_error_t("threshold index must be 0 or 1");
  }
  XRFdc_Threshold_Settings settings{};
  if (XRFdc_GetThresholdSettings(&m_impl->inst, static_cast<u32>(tile), static_cast<u32>(block), &settings) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetThresholdSettings failed");
  }
  return {settings.ThresholdUnderVal[index], settings.ThresholdOverVal[index]};
}

auto rfdc_controller_t::set_threshold(unsigned tile, unsigned block, unsigned index, unsigned under_val, unsigned over_val) -> void
{
  if (index > 1)
  {
    throw rfdc_error_t("threshold index must be 0 or 1");
  }
  XRFdc_Threshold_Settings settings{};
  if (XRFdc_GetThresholdSettings(&m_impl->inst, static_cast<u32>(tile), static_cast<u32>(block), &settings) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetThresholdSettings failed (reading current settings before update)");
  }
  settings.ThresholdUnderVal[index] = under_val;
  settings.ThresholdOverVal[index] = over_val;
  settings.UpdateThreshold = (index == 0) ? XRFDC_UPDATE_THRESHOLD_0 : XRFDC_UPDATE_THRESHOLD_1;
  if (XRFdc_SetThresholdSettings(&m_impl->inst, static_cast<u32>(tile), static_cast<u32>(block), &settings) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_SetThresholdSettings failed");
  }
}

auto rfdc_controller_t::get_decoder_mode(unsigned tile, unsigned block) -> unsigned
{
  u32 mode = 0;
  if (XRFdc_GetDecoderMode(&m_impl->inst, static_cast<u32>(tile), static_cast<u32>(block), &mode) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetDecoderMode failed");
  }
  return mode;
}

auto rfdc_controller_t::set_decoder_mode(unsigned tile, unsigned block, unsigned mode) -> void
{
  if (mode != XRFDC_DECODER_MAX_SNR_MODE and mode != XRFDC_DECODER_MAX_LINEARITY_MODE)
  {
    throw rfdc_error_t("decoder mode must be 1 (max-snr) or 2 (max-linearity)");
  }
  if (XRFdc_SetDecoderMode(&m_impl->inst, static_cast<u32>(tile), static_cast<u32>(block), static_cast<u32>(mode)) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_SetDecoderMode failed");
  }
}

auto rfdc_controller_t::get_output_current(unsigned tile, unsigned block) -> unsigned
{
  u32 curr = 0;
  if (XRFdc_GetOutputCurr(&m_impl->inst, static_cast<u32>(tile), static_cast<u32>(block), &curr) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetOutputCurr failed");
  }
  return curr;
}

auto rfdc_controller_t::set_output_current(unsigned tile, unsigned block, unsigned microamps) -> void
{
  if (XRFdc_SetDACVOP(&m_impl->inst, static_cast<u32>(tile), static_cast<u32>(block), static_cast<u32>(microamps)) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_SetDACVOP failed - check microamps is within your DAC's valid VOP range (see PG269)");
  }
}

} // namespace rfcli
