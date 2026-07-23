#include "rfcli/cli/parsers.hpp"

#include <string>
#include <utility>

namespace rfcli::cli
{

namespace
{

auto sel_type_tile_block(argparse::ArgumentParser& p) -> void
{
  p.add_argument("type").choices("adc", "dac").help("adc or dac");
  p.add_argument("tile").scan<'u', unsigned>().help("tile index 0-3");
  p.add_argument("block").scan<'u', unsigned>().help("block index 0-3");
}

auto sel_tile_block(argparse::ArgumentParser& p) -> void
{
  p.add_argument("tile").scan<'u', unsigned>().help("tile index 0-3");
  p.add_argument("block").scan<'u', unsigned>().help("block index 0-3");
}

auto sel_type_tile(argparse::ArgumentParser& p) -> void
{
  p.add_argument("type").choices("adc", "dac").help("adc or dac");
  p.add_argument("tile").scan<'u', unsigned>().help("tile index 0-3");
}

} // namespace

auto build_parsers() -> cli_parsers_t
{
  cli_parsers_t P;

  auto make_parser = [&](const std::string& name) -> argparse::ArgumentParser& {
    P.storage.push_back(std::make_unique<argparse::ArgumentParser>(name, "", argparse::default_arguments::help));
    return *P.storage.back();
  };

  // Adds a get/set family under `parent`: a `name` subcommand with `get` and
  // `set` children, both taking the same selectors and `set` additionally
  // taking the value arguments. Returns {get, set}.
  auto add_get_set_family = [&](argparse::ArgumentParser& parent, const std::string& name, const std::string& description, auto add_selectors, auto add_value) -> std::pair<argparse::ArgumentParser*, argparse::ArgumentParser*> {
    auto& family = make_parser(name);
    family.add_description(description);
    auto& get_p = make_parser("get");
    add_selectors(get_p);
    family.add_subparser(get_p);

    auto& set_p = make_parser("set");
    add_selectors(set_p);
    add_value(set_p);
    family.add_subparser(set_p);

    parent.add_subparser(family);
    return {&get_p, &set_p};
  };

  auto& program = make_parser("rfcli");
  P.program = &program;
  program.add_description("RF clock and RF Data Converter control for the ZCU208 / CLK104");
  program.add_argument("-c", "--config").help("Path to app-wide configuration JSON file");

  auto& apply_p = make_parser("apply");
  apply_p.add_description("Apply full hardware configuration (clock presets + RFdc tiles/blocks/MTS) from config file");
  program.add_subparser(apply_p);

  auto& config_p = make_parser("config");
  P.config_p = &config_p;
  config_p.add_description("Configuration file management and status");
  auto& config_show_p = make_parser("show");
  P.config_show_p = &config_show_p;
  config_show_p.add_description("Display active configuration settings");
  config_show_p.add_argument("-d", "--detailed")
    .flag()
    .help("Display detailed breakdown of presets, tile PLLs, blocks, and MTS settings");
  config_p.add_subparser(config_show_p);
  program.add_subparser(config_p);

  auto& check_p = make_parser("check");
  check_p.add_description("Run full diagnostic check across system environment, devicetree, reference clocks, and RFdc tiles");
  program.add_subparser(check_p);

  // ---------------------------------------------------------------
  // clock domain (xrfclk)
  // ---------------------------------------------------------------
  auto& clock_p = make_parser("clock");
  P.clock_p = &clock_p;
  clock_p.add_description("xrfclk: the reference clock chips (LMK04828 + two LMX2594 on the CLK104)");
  clock_p.add_argument("--gpio").scan<'u', unsigned>().help("(before the subcommand) Linux gpio for axi_gpio_spi_mux -- see README.md, 'Finding your GPIO id'");

  auto& status_p = make_parser("status");
  status_p.add_description("Print LMK/LMX1/LMX2 PLL lock status");
  clock_p.add_subparser(status_p);

  auto& clock_check_p = make_parser("check");
  clock_check_p.add_description("Run diagnostic check on clock subsystem");
  clock_p.add_subparser(clock_check_p);

  auto& monitor_p = make_parser("monitor");
  P.monitor_p = &monitor_p;
  monitor_p.add_description("Poll status repeatedly until Ctrl-C");
  monitor_p.add_argument("--interval-ms").default_value(500u).scan<'u', unsigned>();
  clock_p.add_subparser(monitor_p);

  auto& read_p = make_parser("read");
  P.read_p = &read_p;
  read_p.add_description("Read one register");
  read_p.add_argument("chip").choices("lmk", "lmx1", "lmx2").help("lmk, lmx1, or lmx2");
  read_p.add_argument("addr_hex").scan<'x', unsigned>().help("register address, hex");
  clock_p.add_subparser(read_p);

  auto& write_p = make_parser("write");
  P.write_p = &write_p;
  write_p.add_description("Write one register");
  write_p.add_argument("chip").choices("lmk", "lmx1", "lmx2").help("lmk, lmx1, or lmx2");
  write_p.add_argument("addr_hex").scan<'x', unsigned>().help("register address, hex");
  write_p.add_argument("data_hex").scan<'x', unsigned>().help("register data, hex");
  clock_p.add_subparser(write_p);

  auto& set_one_p = make_parser("set-one");
  P.set_one_p = &set_one_p;
  set_one_p.add_description("Load a pre-generated config onto one chip");
  set_one_p.add_argument("chip").choices("lmk", "lmx1", "lmx2").help("lmk, lmx1, or lmx2");
  set_one_p.add_argument("config_id").scan<'u', unsigned>().help("index into the pre-generated config table");
  clock_p.add_subparser(set_one_p);

  auto& set_all_p = make_parser("set-all");
  P.set_all_p = &set_all_p;
  set_all_p.add_description("Load pre-generated configs onto all three chips");
  set_all_p.add_argument("lmk_id").scan<'u', unsigned>().help("config id for the LMK04828");
  set_all_p.add_argument("lmx1_id").scan<'u', unsigned>().help("config id for LMX2594 #1");
  set_all_p.add_argument("lmx2_id").scan<'u', unsigned>().help("config id for LMX2594 #2");
  clock_p.add_subparser(set_all_p);

  auto& preset_p = make_parser("preset");
  P.preset_p = &preset_p;
  preset_p.add_description("Named clock configs from a mapping file");
  auto& preset_list_p = make_parser("list");
  P.preset_list_p = &preset_list_p;
  preset_list_p.add_description("List named presets from a mapping file");
  preset_list_p.add_argument("--file").help("preset mapping file (defaults to active config file)");
  preset_p.add_subparser(preset_list_p);
  auto& preset_apply_p = make_parser("apply");
  P.preset_apply_p = &preset_apply_p;
  preset_apply_p.add_description("Apply a named preset");
  preset_apply_p.add_argument("name").help("preset name from the mapping file");
  preset_apply_p.add_argument("--file").help("preset mapping file (defaults to active config file)");
  preset_p.add_subparser(preset_apply_p);
  clock_p.add_subparser(preset_p);

  program.add_subparser(clock_p);

  // ---------------------------------------------------------------
  // dc domain (xrfdc)
  // ---------------------------------------------------------------
  auto& dc_p = make_parser("dc");
  P.dc_p = &dc_p;
  dc_p.add_description("xrfdc: the RF Data Converter tiles (NCO/mixer, calibration, MTS, ...)");
  dc_p.add_epilog("Shorthand aliases: mon, decim, interp, fabdiv, fabrate, nyq, cdelay, cal-mode, decoder, vop, thresh, tstatus, bstatus, up, down -- see README.md.");
  dc_p.add_argument("--device-id").scan<'u', unsigned>().help("(before the subcommand) which RFdc IP instance, if more than one");

  auto& dc_apply_p = make_parser("apply");
  dc_apply_p.add_description("Apply RFdc configuration profile from config file");
  dc_p.add_subparser(dc_apply_p);

  auto& dc_check_p = make_parser("check");
  dc_check_p.add_description("Run diagnostic check on RF Data Converter tiles");
  dc_p.add_subparser(dc_check_p);

  auto& channels_p = make_parser("channels");
  channels_p.add_description("List every (tile,block) slot and whether it's enabled");
  dc_p.add_subparser(channels_p);

  auto& tile_status_p = make_parser("tile-status");
  tile_status_p.add_description("Per-tile enable/state/PLL for all 8 tiles");
  dc_p.add_subparser(tile_status_p);

  auto& block_status_p = make_parser("block-status");
  P.block_status_p = &block_status_p;
  block_status_p.add_description("Per-block FIFO/data-path clock status");
  sel_type_tile_block(block_status_p);
  dc_p.add_subparser(block_status_p);

  auto add_lifecycle = [&](const std::string& name, const std::string& desc) -> argparse::ArgumentParser& {
    auto& p = make_parser(name);
    p.add_description(desc);
    p.add_argument("type").choices("adc", "dac").help("adc or dac");
    p.add_argument("tile").help("tile index 0-3, or 'all'");
    dc_p.add_subparser(p);
    return p;
  };
  P.startup_p = &add_lifecycle("startup", "XRFdc_StartUp");
  P.shutdown_p = &add_lifecycle("shutdown", "XRFdc_Shutdown");
  P.reset_p = &add_lifecycle("reset", "XRFdc_Reset");

  std::tie(P.pll_get_p, P.pll_set_p) = add_get_set_family(dc_p, "pll", "Tile PLL: lock status/config (get), reconfigure clock source (set)", sel_type_tile, [](argparse::ArgumentParser& p) {
    p.add_argument("source").choices("internal", "external").help("clock source");
    p.add_argument("ref_clk_mhz").scan<'g', double>().help("MHz (or a value with hz/khz/mhz/ghz suffix, e.g. 2.4ghz)");
    p.add_argument("sample_rate_mhz").scan<'g', double>().help("MHz (or a value with hz/khz/mhz/ghz suffix, e.g. 2.94912ghz)");
  });

  std::tie(P.nco_get_p, P.nco_set_p) = add_get_set_family(dc_p, "nco", "NCO frequency (read-modify-write: only the frequency changes)", sel_type_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("freq_mhz").scan<'g', double>().help("MHz (or a value with hz/khz/mhz/ghz suffix, e.g. -2.4ghz)");
  });

  std::tie(P.decim_get_p, P.decim_set_p) = add_get_set_family(dc_p, "decimation", "ADC decimation factor", sel_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("factor").scan<'u', unsigned>().help("0 (off) or one of 1/2/3/4/5/6/8/10/12/16/20/24/40");
  });

  std::tie(P.interp_get_p, P.interp_set_p) = add_get_set_family(dc_p, "interpolation", "DAC interpolation factor", sel_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("factor").scan<'u', unsigned>().help("0 (off) or one of 1/2/3/4/5/6/8/10/12/16/20/24/40");
  });

  std::tie(P.fifo_get_p, P.fifo_set_p) = add_get_set_family(dc_p, "fifo", "Tile-level FIFO enable", sel_type_tile, [](argparse::ArgumentParser& p) {
    p.add_argument("enable").scan<'u', unsigned>().help("0 or 1");
  });

  std::tie(P.fabdiv_get_p, P.fabdiv_set_p) = add_get_set_family(dc_p, "fab-clk-div", "Fabric clock divider", sel_type_tile, [](argparse::ArgumentParser& p) {
    p.add_argument("divisor").scan<'u', unsigned>().help("one of 1/2/4/8/16");
  });

  std::tie(P.fabrate_get_p, P.fabrate_set_p) = add_get_set_family(dc_p, "fabric-rate", "Fabric valid-words-per-cycle rate", sel_type_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("words").scan<'u', unsigned>().help("fabric valid words per cycle");
  });

  std::tie(P.nyq_get_p, P.nyq_set_p) = add_get_set_family(dc_p, "nyquist", "Nyquist zone", sel_type_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("zone").choices("odd", "even").help("odd or even");
  });

  std::tie(P.qmc_get_p, P.qmc_set_p) = add_get_set_family(dc_p, "qmc", "Gain/phase/offset correction (read-modify-write)", sel_type_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("gain_enable").scan<'u', unsigned>().help("0 or 1");
    p.add_argument("gain").scan<'g', double>().help("gain correction factor");
    p.add_argument("phase_enable").scan<'u', unsigned>().help("0 or 1");
    p.add_argument("phase").scan<'g', double>().help("phase correction factor");
    p.add_argument("offset").scan<'g', double>().help("offset correction factor");
  });

  std::tie(P.cdelay_get_p, P.cdelay_set_p) = add_get_set_family(dc_p, "coarse-delay", "Coarse delay (read-modify-write)", sel_type_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("delay").scan<'u', unsigned>().help("coarse delay value");
  });

  std::tie(P.calmode_get_p, P.calmode_set_p) = add_get_set_family(dc_p, "calibration-mode", "ADC calibration mode", sel_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("mode").scan<'u', unsigned>().help("0 (auto), 1, or 2");
  });

  std::tie(P.invsinc_get_p, P.invsinc_set_p) = add_get_set_family(dc_p, "inv-sinc", "DAC inverse-sinc FIR (second Nyquist zone)", sel_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("mode").scan<'u', unsigned>().help("inverse-sinc FIR mode");
  });

  std::tie(P.thresh_get_p, P.thresh_set_p) = add_get_set_family(
    dc_p, "threshold", "ADC threshold detector (0 or 1) under/over values",
    [](argparse::ArgumentParser& p) {
      p.add_argument("tile").scan<'u', unsigned>().help("tile index 0-3");
      p.add_argument("block").scan<'u', unsigned>().help("block index 0-3");
      p.add_argument("index").scan<'u', unsigned>().help("0 or 1");
    },
    [](argparse::ArgumentParser& p) {
      p.add_argument("under").scan<'u', unsigned>().help("threshold-under code");
      p.add_argument("over").scan<'u', unsigned>().help("threshold-over code");
    });

  std::tie(P.decoder_get_p, P.decoder_set_p) = add_get_set_family(dc_p, "decoder-mode", "DAC decoder mode", sel_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("mode").scan<'u', unsigned>().help("1 (max-snr) or 2 (max-linearity)");
  });

  std::tie(P.outcurr_get_p, P.outcurr_set_p) = add_get_set_family(dc_p, "output-current", "DAC output current (XRFdc_SetDACVOP)", sel_tile_block, [](argparse::ArgumentParser& p) {
    p.add_argument("microamps").scan<'u', unsigned>().help("microamps (inferred unit -- see README)");
  });

  auto& mts_p = make_parser("mts");
  P.mts_p = &mts_p;
  mts_p.add_description("Multi-Tile Synchronization");
  auto& mts_sync_p = make_parser("sync");
  P.mts_sync_p = &mts_sync_p;
  mts_sync_p.add_description("Run MTS for a tile group (bitmask) against a reference tile");
  mts_sync_p.add_argument("type").choices("adc", "dac").help("adc or dac");
  mts_sync_p.add_argument("tiles_mask_hex").scan<'x', unsigned>().help("bitmask of participating tiles, hex (e.g. 3 = tiles 0,1)");
  mts_sync_p.add_argument("ref_tile").scan<'u', unsigned>().help("reference tile index 0-3");
  mts_p.add_subparser(mts_sync_p);
  auto& mts_enabled_p = make_parser("enabled");
  P.mts_enabled_p = &mts_enabled_p;
  mts_enabled_p.add_description("Check whether MTS is enabled for a tile");
  mts_enabled_p.add_argument("type").choices("adc", "dac").help("adc or dac");
  mts_enabled_p.add_argument("tile").scan<'u', unsigned>().help("tile index 0-3");
  mts_p.add_subparser(mts_enabled_p);
  dc_p.add_subparser(mts_p);

  program.add_subparser(dc_p);

  return P;
}

} // namespace rfcli::cli
