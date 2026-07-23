#pragma once

#include "rfcli/rfdc_compat.hpp"
#include "rfcli/rfdc_controller.hpp"

#if !RFCLI_HAVE_REAL_XRFDC_HEADER
#error "the real rfdc_controller_real*.cpp sources require the real xrfdc.h (and libmetal headers) on the include path"
#endif

#include <string>
#include <utility>

namespace rfcli
{

struct rfdc_controller_t::impl_t
{
  XRFdc inst{};
  struct metal_device* device_ptr = nullptr;
};

namespace detail
{

inline auto type_to_xrfdc(converter_type_e t) -> u32
{
  return t == converter_type_e::adc ? XRFDC_ADC_TILE : XRFDC_DAC_TILE;
}

inline auto factor_to_code(unsigned factor) -> u32
{
  switch (factor)
  {
  case 0:
    return XRFDC_INTERP_DECIM_OFF;
  case 1:
    return XRFDC_INTERP_DECIM_1X;
  case 2:
    return XRFDC_INTERP_DECIM_2X;
  case 3:
    return XRFDC_INTERP_DECIM_3X;
  case 4:
    return XRFDC_INTERP_DECIM_4X;
  case 5:
    return XRFDC_INTERP_DECIM_5X;
  case 6:
    return XRFDC_INTERP_DECIM_6X;
  case 8:
    return XRFDC_INTERP_DECIM_8X;
  case 10:
    return XRFDC_INTERP_DECIM_10X;
  case 12:
    return XRFDC_INTERP_DECIM_12X;
  case 16:
    return XRFDC_INTERP_DECIM_16X;
  case 20:
    return XRFDC_INTERP_DECIM_20X;
  case 24:
    return XRFDC_INTERP_DECIM_24X;
  case 40:
    return XRFDC_INTERP_DECIM_40X;
  default:
    throw rfdc_error_t("unsupported factor " + std::to_string(factor) +
                       " (expected 0 [off], or one of 1/2/3/4/5/6/8/10/12/16/20/24/40)");
  }
}

inline auto code_to_factor(u32 code) -> unsigned
{
  static const std::pair<u32, unsigned> table[] = {
    {XRFDC_INTERP_DECIM_OFF, 0},   {XRFDC_INTERP_DECIM_1X, 1},
    {XRFDC_INTERP_DECIM_2X, 2},   {XRFDC_INTERP_DECIM_3X, 3},
    {XRFDC_INTERP_DECIM_4X, 4},   {XRFDC_INTERP_DECIM_5X, 5},
    {XRFDC_INTERP_DECIM_6X, 6},   {XRFDC_INTERP_DECIM_8X, 8},
    {XRFDC_INTERP_DECIM_10X, 10}, {XRFDC_INTERP_DECIM_12X, 12},
    {XRFDC_INTERP_DECIM_16X, 16}, {XRFDC_INTERP_DECIM_20X, 20},
    {XRFDC_INTERP_DECIM_24X, 24}, {XRFDC_INTERP_DECIM_40X, 40},
  };
  for (const auto& [c, f] : table)
  {
    if (c == code)
    {
      return f;
    }
  }
  return code;
}

inline auto mixer_type_str(u16 mixer_type) -> std::string
{
  if (mixer_type == XRFDC_MIXER_TYPE_COARSE)
  {
    return "coarse";
  }
  if (mixer_type == XRFDC_MIXER_TYPE_FINE)
  {
    return "fine";
  }
  return "type=" + std::to_string(mixer_type);
}

inline auto mixer_mode_str(u16 mode) -> std::string
{
  if (mode == XRFDC_MIXER_MODE_C2C)
  {
    return "c2c";
  }
  if (mode == XRFDC_MIXER_MODE_C2R)
  {
    return "c2r";
  }
  if (mode == XRFDC_MIXER_MODE_R2C)
  {
    return "r2c";
  }
  return "mode=" + std::to_string(mode);
}

inline auto coarse_mix_str(u32 val) -> std::string
{
  if (val == XRFDC_COARSE_MIX_OFF)
  {
    return "off";
  }
  if (val == XRFDC_COARSE_MIX_BYPASS)
  {
    return "bypass";
  }
  if (val == XRFDC_COARSE_MIX_SAMPLE_FREQ_BY_FOUR)
  {
    return "fs/4";
  }
  if (val == XRFDC_COARSE_MIX_MIN_SAMPLE_FREQ_BY_FOUR)
  {
    return "-fs/4";
  }
  return "coarse=" + std::to_string(val);
}

} // namespace detail
} // namespace rfcli
