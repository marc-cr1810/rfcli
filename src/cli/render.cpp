#include "rfcli/cli/render.hpp"

#include "rfcli/cli/json_out.hpp"

#include <print>
#include <ranges>
#include <string>

namespace rfcli::cli
{

using chip_e = rfcli::chip_e;

auto print_status(rfcli::clock_controller_t& cc, bool json_mode, color_t clr) -> void
{
  bool lmk_p1 = cc.lmk_pll1_locked();
  bool lmk_p2 = cc.lmk_pll2_locked();
  bool lmx1 = cc.lmx_locked(chip_e::lmx1);
  bool lmx2 = cc.lmx_locked(chip_e::lmx2);

  if (json_mode)
  {
    std::println("{{\n  \"lmk\": {{\n    \"pll1\": \"{}\",\n    \"pll2\": \"{}\"\n  }},\n  \"lmx1\": {{\n    \"pll\": \"{}\"\n  }},\n  \"lmx2\": {{\n    \"pll\": \"{}\"\n  }}\n}}",
                 lmk_p1 ? "locked" : "unlocked",
                 lmk_p2 ? "locked" : "unlocked",
                 lmx1 ? "locked" : "unlocked",
                 lmx2 ? "locked" : "unlocked");
    return;
  }

  auto badge_lock = [&](bool locked) {
    if (locked)
    {
      return std::string(clr.bold_green()) + "[ LOCKED ]" + clr.reset();
    }
    return std::string(clr.bold_red()) + "[UNLOCKED]" + clr.reset();
  };

  std::println("{}CHIP    PLL STATUS{}", clr.bold_cyan(), clr.reset());
  std::println("lmk     PLL1: {}  PLL2: {}", badge_lock(lmk_p1), badge_lock(lmk_p2));
  std::println("lmx1    {}", badge_lock(lmx1));
  std::println("lmx2    {}", badge_lock(lmx2));
}

auto print_mts_result(const rfcli::mts_result_t& r, unsigned tiles_mask, bool json_mode, color_t clr) -> void
{
  if (json_mode)
  {
    std::println("{{");
    std::println("  \"ok\": {},", r.ok ? "true" : "false");
    std::println("  \"raw_status\": {},", r.raw_status);
    std::print("  \"flag_names\": [");
    for (auto [i, name] : std::views::enumerate(r.flag_names))
    {
      std::print("{}\"{}\"", i > 0 ? ", " : "", json_escape(name));
    }
    std::println("],");
    std::println("  \"tiles\": [");
    bool first = true;
    for (unsigned i = 0; i < 4; ++i)
    {
      if ((tiles_mask >> i) & 1u)
      {
        std::print("{}    {{\"tile\": {}, \"latency\": {}, \"offset\": {}}}",
                   first ? "" : ",\n", i, r.latency[i], r.offset[i]);
        first = false;
      }
    }
    std::println("\n  ]");
    std::println("}}");
    return;
  }

  std::println("{}MTS Synchronization:{} {}{}{} (raw_status=0x{:x})",
               clr.bold_cyan(), clr.reset(),
               r.ok ? clr.bold_green() : clr.bold_red(),
               r.ok ? "[ OK ]" : "[FAILED]",
               clr.reset(),
               r.raw_status);
  if (not r.flag_names.empty())
  {
    std::print("  {}flags:{}", clr.yellow(), clr.reset());
    for (const auto& f : r.flag_names)
    {
      std::print(" {}{}{}", clr.bold_yellow(), f, clr.reset());
    }
    std::println();
  }
  for (unsigned i = 0; i < 4; ++i)
  {
    if ((tiles_mask >> i) & 1u)
    {
      std::println("  {}tile{}:{} latency={}{}{} offset={}{}{}",
                   clr.yellow(), i, clr.reset(),
                   clr.white(), r.latency[i], clr.reset(),
                   clr.white(), r.offset[i], clr.reset());
    }
  }
}

} // namespace rfcli::cli
