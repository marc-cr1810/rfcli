#pragma once

#include <optional>
#include <string>
#include <vector>

namespace rfcli
{

struct clock_preset_t
{
  std::string name;
  unsigned lmk_id;
  unsigned lmx1_id;
  unsigned lmx2_id;
  std::string description;
};

// Loads clock presets from a JSON configuration file.
auto load_presets(const std::string& path) -> std::vector<clock_preset_t>;

auto find_preset(const std::vector<clock_preset_t>& presets, const std::string& name) -> std::optional<clock_preset_t>;

} // namespace rfcli
