#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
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
auto load_presets(const std::filesystem::path& path) -> std::expected<std::vector<clock_preset_t>, std::string>;

auto find_preset(const std::vector<clock_preset_t>& presets, std::string_view name) -> std::optional<clock_preset_t>;

} // namespace rfcli
