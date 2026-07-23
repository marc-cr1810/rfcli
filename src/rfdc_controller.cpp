#include "rfdc_controller_impl.hpp"

namespace rfcli
{
using namespace detail;

rfdc_controller_t::rfdc_controller_t(unsigned device_id)
  : m_impl(std::make_unique<impl_t>())
{
  struct metal_init_params init_param = METAL_INIT_DEFAULTS;
  if (metal_init(&init_param) != 0)
  {
    throw rfdc_error_t("metal_init failed");
  }

  XRFdc_Config* config_ptr = XRFdc_LookupConfig(static_cast<u16>(device_id));
  if (config_ptr == nullptr)
  {
    throw rfdc_error_t("XRFdc_LookupConfig(" + std::to_string(device_id) +
                       ") failed - no RF Data Converter found at that device id");
  }

  if (XRFdc_RegisterMetal(&m_impl->inst, static_cast<u16>(device_id), &m_impl->device_ptr) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_RegisterMetal failed");
  }

  if (XRFdc_CfgInitialize(&m_impl->inst, config_ptr) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_CfgInitialize failed");
  }
}

rfdc_controller_t::~rfdc_controller_t() = default;
rfdc_controller_t::rfdc_controller_t(rfdc_controller_t&&) noexcept = default;
auto rfdc_controller_t::operator=(rfdc_controller_t&&) noexcept -> rfdc_controller_t& = default;

auto rfdc_controller_t::channel_enabled(converter_type_e type, unsigned tile, unsigned block) -> bool
{
  if (type == converter_type_e::adc)
  {
    return XRFdc_IsADCBlockEnabled(&m_impl->inst, static_cast<u16>(tile), static_cast<u16>(block)) != 0;
  }
  return XRFdc_IsDACBlockEnabled(&m_impl->inst, static_cast<u16>(tile), static_cast<u16>(block)) != 0;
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
  XRFdc_Mixer_Settings settings{};
  if (XRFdc_GetMixerSettings(&m_impl->inst, type_to_xrfdc(type), static_cast<u16>(tile), static_cast<u16>(block), &settings) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetMixerSettings failed");
  }
  mixer_info_t info;
  info.freq_mhz = settings.Freq;
  info.phase_offset_deg = settings.PhaseOffset;
  info.mixer_type = mixer_type_str(settings.MixerType);
  info.mixer_mode = mixer_mode_str(settings.MixerMode);
  info.coarse_mix = coarse_mix_str(settings.CoarseMixFreq);
  return info;
}

auto rfdc_controller_t::set_nco_freq_mhz(converter_type_e type, unsigned tile, unsigned block, double freq_mhz) -> void
{
  XRFdc_Mixer_Settings settings{};
  if (XRFdc_GetMixerSettings(&m_impl->inst, type_to_xrfdc(type), static_cast<u16>(tile), static_cast<u16>(block), &settings) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetMixerSettings failed (reading current settings before update)");
  }
  settings.Freq = freq_mhz;
  if (XRFdc_SetMixerSettings(&m_impl->inst, type_to_xrfdc(type), static_cast<u16>(tile), static_cast<u16>(block), &settings) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_SetMixerSettings failed");
  }
}

auto rfdc_controller_t::get_decimation(unsigned tile, unsigned block) -> unsigned
{
  u32 code = 0;
  if (XRFdc_GetDecimationFactor(&m_impl->inst, static_cast<u16>(tile), static_cast<u16>(block), &code) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetDecimationFactor failed");
  }
  return code_to_factor(code);
}

auto rfdc_controller_t::set_decimation(unsigned tile, unsigned block, unsigned factor) -> void
{
  if (XRFdc_SetDecimationFactor(&m_impl->inst, static_cast<u16>(tile), static_cast<u16>(block), factor_to_code(factor)) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_SetDecimationFactor failed");
  }
}

auto rfdc_controller_t::get_interpolation(unsigned tile, unsigned block) -> unsigned
{
  u32 code = 0;
  if (XRFdc_GetInterpolationFactor(&m_impl->inst, static_cast<u16>(tile), static_cast<u16>(block), &code) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetInterpolationFactor failed");
  }
  return code_to_factor(code);
}

auto rfdc_controller_t::set_interpolation(unsigned tile, unsigned block, unsigned factor) -> void
{
  if (XRFdc_SetInterpolationFactor(&m_impl->inst, static_cast<u16>(tile), static_cast<u16>(block), factor_to_code(factor)) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_SetInterpolationFactor failed");
  }
}

auto rfdc_controller_t::get_block_status(converter_type_e type, unsigned tile, unsigned block) -> block_status_t
{
  XRFdc_BlockStatus status{};
  if (XRFdc_GetBlockStatus(&m_impl->inst, type_to_xrfdc(type), static_cast<u16>(tile), static_cast<u16>(block), &status) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetBlockStatus failed");
  }
  block_status_t out;
  out.data_path_clocks_ok = status.DataPathClocksStatus != 0;
  out.fifo_enabled = status.IsFIFOFlagsEnabled != 0;
  out.fifo_flags_asserted = status.IsFIFOFlagsAsserted != 0;
  return out;
}

} // namespace rfcli
