#include "rfdc_controller_impl.hpp"

namespace rfcli
{
using namespace detail;

namespace
{

auto fab_div_to_code(unsigned divisor) -> u16
{
  switch (divisor)
  {
  case 1:
    return XRFDC_FAB_CLK_DIV1;
  case 2:
    return XRFDC_FAB_CLK_DIV2;
  case 4:
    return XRFDC_FAB_CLK_DIV4;
  case 8:
    return XRFDC_FAB_CLK_DIV8;
  case 16:
    return XRFDC_FAB_CLK_DIV16;
  default:
    throw rfdc_error_t("fabric clock divisor must be one of 1/2/4/8/16, got " + std::to_string(divisor));
  }
}

auto fab_code_to_div(u16 code) -> unsigned
{
  if (code == XRFDC_FAB_CLK_DIV1)
  {
    return 1;
  }
  if (code == XRFDC_FAB_CLK_DIV2)
  {
    return 2;
  }
  if (code == XRFDC_FAB_CLK_DIV4)
  {
    return 4;
  }
  if (code == XRFDC_FAB_CLK_DIV8)
  {
    return 8;
  }
  if (code == XRFDC_FAB_CLK_DIV16)
  {
    return 16;
  }
  return code;
}

} // namespace

auto rfdc_controller_t::get_fifo_enabled(converter_type_e type, unsigned tile) -> bool
{
  u8 enabled = 0;
  if (XRFdc_GetFIFOStatus(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), &enabled) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetFIFOStatus failed");
  }
  return enabled != 0;
}

auto rfdc_controller_t::set_fifo_enabled(converter_type_e type, unsigned tile, bool enable) -> void
{
  if (XRFdc_SetupFIFO(&m_impl->inst, type_to_xrfdc(type), static_cast<int>(tile), enable ? 1 : 0) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_SetupFIFO failed");
  }
}

auto rfdc_controller_t::get_fab_clk_div(converter_type_e type, unsigned tile) -> unsigned
{
  u16 code = 0;
  if (XRFdc_GetFabClkOutDiv(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), &code) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetFabClkOutDiv failed");
  }
  return fab_code_to_div(code);
}

auto rfdc_controller_t::set_fab_clk_div(converter_type_e type, unsigned tile, unsigned divisor) -> void
{
  if (XRFdc_SetFabClkOutDiv(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), fab_div_to_code(divisor)) != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_SetFabClkOutDiv failed");
  }
}

auto rfdc_controller_t::get_fabric_rate(converter_type_e type, unsigned tile, unsigned block) -> unsigned
{
  u32 words = 0;
  u32 status;
  if (type == converter_type_e::adc)
  {
    status = XRFdc_GetFabRdVldWords(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), static_cast<u32>(block), &words);
  }
  else
  {
    status = XRFdc_GetFabWrVldWords(&m_impl->inst, type_to_xrfdc(type), static_cast<u32>(tile), static_cast<u32>(block), &words);
  }
  if (status != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_GetFab{Rd,Wr}VldWords failed");
  }
  return words;
}

auto rfdc_controller_t::set_fabric_rate(converter_type_e type, unsigned tile, unsigned block, unsigned words) -> void
{
  u32 status;
  if (type == converter_type_e::adc)
  {
    status = XRFdc_SetFabRdVldWords(&m_impl->inst, static_cast<u32>(tile), static_cast<u32>(block), static_cast<u32>(words));
  }
  else
  {
    status = XRFdc_SetFabWrVldWords(&m_impl->inst, static_cast<u32>(tile), static_cast<u32>(block), static_cast<u32>(words));
  }
  if (status != XRFDC_SUCCESS)
  {
    throw rfdc_error_t("XRFdc_SetFab{Rd,Wr}VldWords failed");
  }
}

} // namespace rfcli
