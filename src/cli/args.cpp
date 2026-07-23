#include "rfcli/cli/args.hpp"

#include "rfcli/cli/color.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <print>
#include <sstream>
#include <stdexcept>

namespace rfcli::cli
{

[[noreturn]] auto fail(const std::string& message) -> void
{
  color_t clr{use_color()};
  std::println(stderr, "{}error: {}{}", clr.bold_red(), clr.reset(), message);
  std::println(stderr, "Run 'rfcli --help' for usage.");
  std::exit(2);
}

auto tile_or_all(const std::string& s) -> int
{
  if (s == "all")
  {
    return -1;
  }
  try
  {
    std::size_t pos = 0;
    int v = std::stoi(s, &pos);
    if (pos != s.size() || v < 0)
    {
      throw std::invalid_argument(s);
    }
    return v;
  }
  catch (...)
  {
    fail("expected a tile number (0-3) or 'all', got '" + s + "'");
  }
}

auto frequency_token_to_mhz(const std::string& token) -> std::optional<std::string>
{
  struct unit_suffix_t
  {
    const char* suffix;
    double to_mhz;
  };
  static const unit_suffix_t units[] = {
    {"ghz", 1000.0},
    {"mhz", 1.0},
    {"khz", 0.001},
    {"hz", 0.000001},
  };

  std::string lower = token;
  std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

  for (const auto& u : units)
  {
    std::size_t len = std::strlen(u.suffix);
    if (lower.size() <= len || lower.compare(lower.size() - len, len, u.suffix) != 0)
    {
      continue;
    }
    std::string numeric_part = token.substr(0, token.size() - len);
    try
    {
      std::size_t pos = 0;
      double value = std::stod(numeric_part, &pos);
      if (pos != numeric_part.size())
      {
        return std::nullopt;
      }
      std::ostringstream oss;
      oss.precision(15);
      oss << (value * u.to_mhz);
      return oss.str();
    }
    catch (...)
    {
      return std::nullopt;
    }
  }
  return std::nullopt;
}

auto command_aliases() -> const std::unordered_map<std::string, std::string>&
{
  static const std::unordered_map<std::string, std::string> aliases = {
    {"chk", "check"},
    {"mon", "monitor"},
    {"decim", "decimation"},
    {"interp", "interpolation"},
    {"fabdiv", "fab-clk-div"},
    {"fabrate", "fabric-rate"},
    {"nyq", "nyquist"},
    {"cdelay", "coarse-delay"},
    {"cal-mode", "calibration-mode"},
    {"decoder", "decoder-mode"},
    {"vop", "output-current"},
    {"thresh", "threshold"},
    {"tstatus", "tile-status"},
    {"bstatus", "block-status"},
    {"up", "startup"},
    {"down", "shutdown"},
  };
  return aliases;
}

auto preprocess_args(int argc, char** argv) -> preprocessed_args_t
{
  preprocessed_args_t out;

  std::vector<std::string> raw_args(argv, argv + argc);
  out.args.reserve(raw_args.size());

  for (const auto& arg : raw_args)
  {
    if (arg == "--json" or arg == "-j")
    {
      out.json_output = true;
      continue;
    }
    if (arg == "--no-color")
    {
      out.force_no_color = true;
      continue;
    }

    auto it = command_aliases().find(arg);
    if (it != command_aliases().end())
    {
      out.args.push_back(it->second);
      continue;
    }
    if (auto rewritten = frequency_token_to_mhz(arg))
    {
      out.args.push_back(*rewritten);
    }
    else
    {
      out.args.push_back(arg);
    }
  }

  return out;
}

} // namespace rfcli::cli
