#include "rfcli/cli/color.hpp"

#include <cstdio>
#include <cstdlib>
#include <unistd.h>

namespace rfcli::cli
{

auto use_color(bool force_no_color) -> bool
{
  if (force_no_color or std::getenv("NO_COLOR") != nullptr)
  {
    return false;
  }
  return isatty(fileno(stdout)) != 0;
}

} // namespace rfcli::cli
