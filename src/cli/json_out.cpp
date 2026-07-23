#include "rfcli/cli/json_out.hpp"

#include <iomanip>
#include <sstream>

namespace rfcli::cli
{

auto json_escape(const std::string& s) -> std::string
{
  std::ostringstream o;
  for (char c : s)
  {
    switch (c)
    {
      case '"': o << "\\\""; break;
      case '\\': o << "\\\\"; break;
      case '\b': o << "\\b"; break;
      case '\f': o << "\\f"; break;
      case '\n': o << "\\n"; break;
      case '\r': o << "\\r"; break;
      case '\t': o << "\\t"; break;
      default:
        if (static_cast<unsigned char>(c) <= 0x1f)
        {
          o << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(c);
        }
        else
        {
          o << c;
        }
    }
  }
  return o.str();
}

} // namespace rfcli::cli
