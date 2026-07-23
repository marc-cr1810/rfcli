#pragma once

namespace rfcli::cli
{

// ANSI colour escape helpers. Every accessor returns an empty string when
// `enabled` is false, so call sites can splice colour codes unconditionally and
// get plain output on non-TTY / NO_COLOR destinations.
struct color_t
{
  bool enabled = false;

  auto reset() const -> const char* { return enabled ? "\033[0m" : ""; }
  auto bold() const -> const char* { return enabled ? "\033[1m" : ""; }
  auto dim() const -> const char* { return enabled ? "\033[90m" : ""; }
  auto cyan() const -> const char* { return enabled ? "\033[36m" : ""; }
  auto bold_cyan() const -> const char* { return enabled ? "\033[1;36m" : ""; }
  auto green() const -> const char* { return enabled ? "\033[32m" : ""; }
  auto bold_green() const -> const char* { return enabled ? "\033[1;32m" : ""; }
  auto magenta() const -> const char* { return enabled ? "\033[35m" : ""; }
  auto bold_magenta() const -> const char* { return enabled ? "\033[1;35m" : ""; }
  auto yellow() const -> const char* { return enabled ? "\033[33m" : ""; }
  auto bold_yellow() const -> const char* { return enabled ? "\033[1;33m" : ""; }
  auto red() const -> const char* { return enabled ? "\033[31m" : ""; }
  auto bold_red() const -> const char* { return enabled ? "\033[1;31m" : ""; }
  auto white() const -> const char* { return enabled ? "\033[1;37m" : ""; }
};

// Decides whether colour should be emitted: never when forced off or when
// NO_COLOR is set, otherwise only when stdout is a terminal.
auto use_color(bool force_no_color = false) -> bool;

} // namespace rfcli::cli
