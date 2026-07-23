#pragma once

#include <argparse/argparse.hpp>

#include <memory>
#include <vector>

namespace rfcli::cli
{

// The full argparse tree for rfcli. `storage` owns every ArgumentParser (they
// are heap-allocated so their addresses stay stable while argparse holds
// references into them); the named pointers below are non-owning handles into
// that storage, used by the command handlers to read parsed arguments.
//
// Only parsers that a handler needs to touch by variable are named here.
// Subcommands that are only ever queried by name (e.g. "channels",
// "tile-status") are reached through their parent's is_subcommand_used(name).
struct cli_parsers_t
{
  std::vector<std::unique_ptr<argparse::ArgumentParser>> storage;

  argparse::ArgumentParser* program = nullptr;

  // config
  argparse::ArgumentParser* config_p = nullptr;
  argparse::ArgumentParser* config_show_p = nullptr;

  // clock
  argparse::ArgumentParser* clock_p = nullptr;
  argparse::ArgumentParser* monitor_p = nullptr;
  argparse::ArgumentParser* read_p = nullptr;
  argparse::ArgumentParser* write_p = nullptr;
  argparse::ArgumentParser* set_one_p = nullptr;
  argparse::ArgumentParser* set_all_p = nullptr;
  argparse::ArgumentParser* preset_p = nullptr;
  argparse::ArgumentParser* preset_list_p = nullptr;
  argparse::ArgumentParser* preset_apply_p = nullptr;

  // dc
  argparse::ArgumentParser* dc_p = nullptr;
  argparse::ArgumentParser* block_status_p = nullptr;
  argparse::ArgumentParser* startup_p = nullptr;
  argparse::ArgumentParser* shutdown_p = nullptr;
  argparse::ArgumentParser* reset_p = nullptr;

  // dc get/set families (each has a "get" and a "set" subparser)
  argparse::ArgumentParser* pll_get_p = nullptr;
  argparse::ArgumentParser* pll_set_p = nullptr;
  argparse::ArgumentParser* nco_get_p = nullptr;
  argparse::ArgumentParser* nco_set_p = nullptr;
  argparse::ArgumentParser* decim_get_p = nullptr;
  argparse::ArgumentParser* decim_set_p = nullptr;
  argparse::ArgumentParser* interp_get_p = nullptr;
  argparse::ArgumentParser* interp_set_p = nullptr;
  argparse::ArgumentParser* fifo_get_p = nullptr;
  argparse::ArgumentParser* fifo_set_p = nullptr;
  argparse::ArgumentParser* fabdiv_get_p = nullptr;
  argparse::ArgumentParser* fabdiv_set_p = nullptr;
  argparse::ArgumentParser* fabrate_get_p = nullptr;
  argparse::ArgumentParser* fabrate_set_p = nullptr;
  argparse::ArgumentParser* nyq_get_p = nullptr;
  argparse::ArgumentParser* nyq_set_p = nullptr;
  argparse::ArgumentParser* qmc_get_p = nullptr;
  argparse::ArgumentParser* qmc_set_p = nullptr;
  argparse::ArgumentParser* cdelay_get_p = nullptr;
  argparse::ArgumentParser* cdelay_set_p = nullptr;
  argparse::ArgumentParser* calmode_get_p = nullptr;
  argparse::ArgumentParser* calmode_set_p = nullptr;
  argparse::ArgumentParser* invsinc_get_p = nullptr;
  argparse::ArgumentParser* invsinc_set_p = nullptr;
  argparse::ArgumentParser* thresh_get_p = nullptr;
  argparse::ArgumentParser* thresh_set_p = nullptr;
  argparse::ArgumentParser* decoder_get_p = nullptr;
  argparse::ArgumentParser* decoder_set_p = nullptr;
  argparse::ArgumentParser* outcurr_get_p = nullptr;
  argparse::ArgumentParser* outcurr_set_p = nullptr;

  // mts
  argparse::ArgumentParser* mts_p = nullptr;
  argparse::ArgumentParser* mts_sync_p = nullptr;
  argparse::ArgumentParser* mts_enabled_p = nullptr;
};

// Builds the complete argparse tree and returns it by value. The storage vector
// keeps every parser alive; the returned handle's pointers stay valid across the
// move (only ownership of the heap objects transfers, not the objects).
auto build_parsers() -> cli_parsers_t;

} // namespace rfcli::cli
