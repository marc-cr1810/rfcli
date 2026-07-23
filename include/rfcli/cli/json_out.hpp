#pragma once

#include <cstddef>
#include <print>
#include <ranges>
#include <string>

namespace rfcli::cli
{

// Escapes a string for embedding inside a JSON string literal (does not add the
// surrounding quotes).
auto json_escape(const std::string& s) -> std::string;

// Prints the body of a pretty-printed JSON array: calls emit(element) for each
// item (emit should print the element's text with no trailing separator or
// newline), appends a "," after every item except the last, and terminates
// each item with a newline.
template <std::ranges::sized_range R, typename Emit>
auto println_comma_separated(const R& items, Emit emit) -> void
{
  const auto count = std::ssize(items);
  for (auto&& [i, item] : std::views::enumerate(items))
  {
    emit(item);
    std::println("{}", i + 1 < count ? "," : "");
  }
}

} // namespace rfcli::cli
