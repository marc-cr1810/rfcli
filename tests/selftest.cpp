#include "rfcli/clock_controller.hpp"
#include "rfcli/config.hpp"
#include "rfcli/preset_table.hpp"
#include "rfcli/rfdc_controller.hpp"
#include <cassert>
#include <print>

namespace
{

auto test_config() -> void
{
  rfcli::clock_controller_t cc(481);
  rfcli::rfdc_controller_t rc(0);

  auto cfg_res = rfcli::load_config_file("rfcli.json");
  assert(cfg_res.has_value());
  const auto& cfg = *cfg_res;
  assert(cfg.hardware.has_value());
  assert(cfg.hardware->gpio == 481);
  assert(cfg.hardware->device_id == 0);

  assert(cfg.clock.has_value());
  assert(cfg.clock->default_preset == "adc_dac_256mhz_160m_baseband");
  assert(cfg.clock->presets.size() >= 2);

  assert(cfg.dc.has_value());
  assert(cfg.dc->tiles.size() == 8);
  assert(cfg.dc->mts.has_value());
  assert(cfg.dc->mts->adc_mask == 15);

  rfcli::apply_config(cfg, &cc, &rc, true, true);

  auto mixer = rc.get_mixer(rfcli::converter_type_e::adc, 0, 0);
  assert(mixer.freq_mhz == 433.92);

  auto mixer_5800 = rc.get_mixer(rfcli::converter_type_e::adc, 3, 1);
  assert(mixer_5800.freq_mhz == 5800.00);

  std::println("app config loading & application (rfcli.json): OK");
}

auto test_rfdc() -> void
{
  rfcli::rfdc_controller_t rc(0);

  assert(rc.channel_enabled(rfcli::converter_type_e::adc, 0, 0) == true);
  assert(rc.channel_enabled(rfcli::converter_type_e::adc, 0, 2) == false);
  assert(rc.channel_enabled(rfcli::converter_type_e::dac, 3, 1) == true);

  auto channels = rc.list_channels();
  assert(channels.size() == 4 * 4 * 2);
  unsigned enabled_count = 0;
  for (const auto& c : channels)
  {
    if (c.enabled)
    {
      ++enabled_count;
    }
  }
  assert(enabled_count == 16);
  std::println("rfdc channel enumeration: OK ({}/{} enabled)", enabled_count, channels.size());

  rc.set_nco_freq_mhz(rfcli::converter_type_e::adc, 0, 0, 245.76);
  auto mixer = rc.get_mixer(rfcli::converter_type_e::adc, 0, 0);
  std::println("rfdc adc[0][0] nco = {:.2f} MHz (expected 245.76)", mixer.freq_mhz);
  assert(mixer.freq_mhz == 245.76);

  rc.set_decimation(1, 0, 4);
  assert(rc.get_decimation(1, 0) == 4);
  rc.set_interpolation(2, 1, 8);
  assert(rc.get_interpolation(2, 1) == 8);
  std::println("rfdc decimation/interpolation round-trip: OK");

  bool threw = false;
  try
  {
    rc.set_decimation(0, 0, 7);
  }
  catch (const rfcli::rfdc_error_t&)
  {
    threw = true;
  }
  assert(threw);
  std::println("rfdc rejects invalid decimation factor: OK");

  auto status_enabled = rc.get_block_status(rfcli::converter_type_e::dac, 0, 0);
  auto status_disabled = rc.get_block_status(rfcli::converter_type_e::dac, 0, 3);
  assert(status_enabled.data_path_clocks_ok == true);
  assert(status_disabled.data_path_clocks_ok == false);
  std::println("rfdc block status: OK");

  assert(rc.get_pll_status(rfcli::converter_type_e::adc, 0).locked == false);
  rc.tile_startup(rfcli::converter_type_e::adc, 0);
  assert(rc.get_pll_status(rfcli::converter_type_e::adc, 0).locked == true);
  rc.tile_shutdown(rfcli::converter_type_e::adc, 0);
  assert(rc.get_pll_status(rfcli::converter_type_e::adc, 0).locked == false);
  rc.tile_startup(rfcli::converter_type_e::adc, -1);
  for (unsigned t = 0; t < 4; ++t)
  {
    assert(rc.get_pll_status(rfcli::converter_type_e::adc, t).locked == true);
  }
  auto tile_statuses = rc.get_tile_status();
  assert(tile_statuses.size() == 8);
  // The `check` command treats TileState 15 as fully operational and PLLState 1
  // as locked. Keep the mock reporting those exact values for a started tile so
  // a running tile passes the diagnostic instead of showing as "Incomplete".
  for (const auto& ts : tile_statuses)
  {
    if (ts.type == rfcli::converter_type_e::adc) // all four ADC tiles started above
    {
      assert(ts.enabled == true);
      assert(ts.tile_state == 15);
      assert(ts.pll_state == 1);
    }
    else // DAC tiles were never started
    {
      assert(ts.enabled == false);
    }
  }
  std::println("rfdc tile lifecycle + pll + diagnostic tile status: OK");

  auto mts = rc.run_mts(rfcli::converter_type_e::dac, 0x3, 0);
  assert(mts.ok == true);
  assert(rc.get_mts_enabled(rfcli::converter_type_e::dac, 0) == true);
  assert(rc.get_mts_enabled(rfcli::converter_type_e::dac, 1) == true);
  assert(rc.get_mts_enabled(rfcli::converter_type_e::dac, 2) == false);
  auto mts_empty = rc.run_mts(rfcli::converter_type_e::dac, 0x0, 0);
  assert(mts_empty.ok == false);
  std::println("rfdc mts sync: OK");

  rc.set_nyquist_zone(rfcli::converter_type_e::adc, 0, 0, "even");
  assert(rc.get_nyquist_zone(rfcli::converter_type_e::adc, 0, 0) == "even");
  rc.set_qmc(rfcli::converter_type_e::adc, 0, 0, true, 1.05, true, -2.5, -4.0);
  auto qmc = rc.get_qmc(rfcli::converter_type_e::adc, 0, 0);
  assert(qmc.gain_enable and qmc.gain_factor == 1.05);
  std::println("rfdc nyquist/qmc round-trip: OK");
}

} // namespace

int main()
{
  rfcli::clock_controller_t cc(481);

  cc.set_all(0, 1, 2);

  assert(cc.lmk_pll1_locked() == true);
  assert(cc.lmk_pll2_locked() == true);
  assert(cc.lmx_locked(rfcli::chip_e::lmx1) == true);
  assert(cc.lmx_locked(rfcli::chip_e::lmx2) == true);
  std::println("lock status after set_all: OK");

  cc.write_reg(rfcli::chip_e::lmx1, 0x2a, 0xbeef);
  unsigned v = cc.read_reg(rfcli::chip_e::lmx1, 0x2a);
  std::println("lmx1[0x2a] = {:#06x} (expected 0xbeef)", v);
  assert(v == 0xbeef);

  cc.write_reg(rfcli::chip_e::lmk, 0x100, 0x7f);
  unsigned lv = cc.read_reg(rfcli::chip_e::lmk, 0x100);
  std::println("lmk[0x100] = {:#04x} (expected 0x7f)", lv);
  assert(lv == 0x7f);

  cc.write_reg(rfcli::chip_e::lmk, 0x101, 0x1ff);
  assert(cc.read_reg(rfcli::chip_e::lmk, 0x101) == 0xff);

  test_rfdc();
  test_config();

  auto presets_res = rfcli::load_presets("clocks.json");
  assert(presets_res.has_value());
  const auto& presets = *presets_res;
  assert(presets.size() == 2);
  auto p1 = rfcli::find_preset(presets, "adc_dac_491p52_mhz");
  assert(p1.has_value());
  assert(p1->lmk_id == 0 and p1->lmx1_id == 0 and p1->lmx2_id == 1);
  assert(p1->description == "491.52 MHz sampling clock reference for ADC and DAC tiles");
  std::println("clock preset table (JSON): OK");

  std::println("all self-test assertions passed");
  return 0;
}
