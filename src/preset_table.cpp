#include "rfcli/preset_table.hpp"

#include <algorithm>
#include <expected>
#include <fstream>
#include <map>
#include <optional>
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

auto load_presets(const std::string& path) -> std::expected<std::vector<clock_preset_t>, std::string>
{
  std::ifstream in(path);
  if (not in)
  {
    return std::unexpected("could not open preset file: " + path);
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
      return std::unexpected("JSON parse error in " + path + ": " + res_config.error().what());
    }
  }

  std::vector<clock_preset_t> presets;
  for (const auto& [name, p] : preset_map)
  {
    std::string desc = p.description.value_or("");
    presets.push_back({name, p.lmk_index, p.lmx1_index, p.lmx2_index, desc});
  }

  return presets;
}

auto find_preset(const std::vector<clock_preset_t>& presets, const std::string& name) -> std::optional<clock_preset_t>
{
  auto it = std::find_if(presets.begin(), presets.end(), [&](const clock_preset_t& p) {
    return p.name == name;
  });

  if (it != presets.end())
  {
    return *it;
  }
  return std::nullopt;
}

} // namespace rfcli
