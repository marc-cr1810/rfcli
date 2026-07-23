#include "rfdc_controller_impl.hpp"

#include <utility>

namespace rfcli {
using namespace detail;

auto rfdc_controller_t::run_mts(converter_type_e type, unsigned tiles_mask,
                                unsigned ref_tile) -> mts_result_t {
  XRFdc_MultiConverter_Sync_Config cfg{};
  if (XRFdc_MultiConverter_Init(&cfg, nullptr, nullptr,
                                static_cast<u32>(ref_tile)) != XRFDC_SUCCESS) {
    throw rfdc_error_t("XRFdc_MultiConverter_Init failed");
  }
  cfg.Tiles = tiles_mask;

  u32 status =
      XRFdc_MultiConverter_Sync(&m_impl->inst, type_to_xrfdc(type), &cfg);

  mts_result_t result{};
  result.ok = (status == XRFDC_MTS_OK);
  result.raw_status = status;

  static const std::pair<u32, const char *> flag_table[] = {
      {XRFDC_MTS_NOT_SUPPORTED, "NOT_SUPPORTED"},
      {XRFDC_MTS_TIMEOUT, "TIMEOUT"},
      {XRFDC_MTS_MARKER_RUN, "MARKER_RUN"},
      {XRFDC_MTS_MARKER_MISM, "MARKER_MISM"},
      {XRFDC_MTS_DELAY_OVER, "DELAY_OVER"},
      {XRFDC_MTS_TARGET_LOW, "TARGET_LOW"},
      {XRFDC_MTS_IP_NOT_READY, "IP_NOT_READY"},
      {XRFDC_MTS_DTC_INVALID, "DTC_INVALID"},
      {XRFDC_MTS_NOT_ENABLED, "NOT_ENABLED"},
      {XRFDC_MTS_SYSREF_GATE_ERROR, "SYSREF_GATE_ERROR"},
      {XRFDC_MTS_SYSREF_FREQ_NDONE, "SYSREF_FREQ_NDONE"},
      {XRFDC_MTS_BAD_REF_TILE, "BAD_REF_TILE"},
  };
  for (const auto &[bit, name] : flag_table) {
    if (status & bit) {
      result.flag_names.emplace_back(name);
    }
  }

  for (unsigned i = 0; i < 4; ++i) {
    result.latency[i] = 0;
    result.offset[i] = 0;
    if ((tiles_mask >> i) & 1u) {
      result.latency[i] = cfg.Latency[i];
      result.offset[i] = cfg.Offset[i];
    }
  }
  return result;
}

auto rfdc_controller_t::get_mts_enabled(converter_type_e type, unsigned tile)
    -> bool {
  u32 enabled = 0;
  if (XRFdc_GetMTSEnable(&m_impl->inst, type_to_xrfdc(type),
                         static_cast<u32>(tile), &enabled) != XRFDC_SUCCESS) {
    throw rfdc_error_t("XRFdc_GetMTSEnable failed");
  }
  return enabled != 0;
}

} // namespace rfcli
