#pragma once

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace rfcli::cli
{

// Prints an error message plus a usage hint to stderr and exits with status 2.
[[noreturn]] auto fail(const std::string& message) -> void;

// Parses a tile selector that is either a number (0-3) or the literal "all"
// (returned as -1). Calls fail() on anything else.
auto tile_or_all(const std::string& s) -> int;

// Rewrites a frequency token with an hz/khz/mhz/ghz suffix into its MHz value
// as a string, so downstream numeric parsing sees plain MHz. Returns nullopt if
// the token has no recognised suffix or a non-numeric mantissa.
auto frequency_token_to_mhz(const std::string& token) -> std::optional<std::string>;

// Shorthand -> canonical subcommand-name map (e.g. "mon" -> "monitor").
auto command_aliases() -> const std::unordered_map<std::string, std::string>&;

// The result of the argv pre-pass: global flags stripped out and the remaining
// tokens normalised (aliases expanded, frequency suffixes rewritten).
struct preprocessed_args_t
{
  std::vector<std::string> args;
  bool json_output = false;
  bool force_no_color = false;
};

// Strips the global --json/-j and --no-color flags, expands command aliases and
// rewrites frequency suffixes, leaving a token list argparse can consume.
auto preprocess_args(int argc, char** argv) -> preprocessed_args_t;

} // namespace rfcli::cli
