#include "rfcli/preset_table.hpp"

#include <algorithm>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <ranges>
#include <rfl/json.hpp>
#include <sstream>

namespace
{

struct json_preset_t
{
  std::optional<std::string> description;
  unsigned lmk_index;
  unsigned lmx1_index;
  unsigned lmx2_index;
};

struct json_config_t
{
  std::map<std::string, json_preset_t> presets;
};

} // namespace

namespace rfcli
{

auto load_presets(const std::filesystem::path& path) -> std::expected<std::vector<clock_preset_t>, std::string>
{
  std::ifstream in(path);
  if (not in)
  {
    return std::unexpected(std::format("could not open preset file: {}", path.string()));
  }

  std::stringstream buffer;
  buffer << in.rdbuf();
  std::string content = buffer.str();

  std::map<std::string, json_preset_t> preset_map;

  auto res_config = rfl::json::read<json_config_t>(content);
  if (res_config)
  {
    preset_map = res_config.value().presets;
  }
  else
  {
    auto res_map = rfl::json::read<std::map<std::string, json_preset_t>>(content);
    if (res_map)
    {
      preset_map = res_map.value();
    }
    else
    {
      return std::unexpected(std::format("JSON parse error in {}: {}", path.string(), res_config.error().what()));
    }
  }

  return preset_map | std::views::transform([](const auto& entry) {
           const auto& [name, p] = entry;
           return clock_preset_t{name, p.lmk_index, p.lmx1_index, p.lmx2_index, p.description.value_or("")};
         }) |
         std::ranges::to<std::vector>();
}

auto find_preset(const std::vector<clock_preset_t>& presets, std::string_view name) -> std::optional<clock_preset_t>
{
  auto it = std::ranges::find(presets, name, &clock_preset_t::name);
  if (it != presets.end())
  {
    return *it;
  }
  return std::nullopt;
}

} // namespace rfcli
