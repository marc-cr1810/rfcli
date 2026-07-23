#pragma once

#include "rfcli/xrfclk_compat.hpp"

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace rfcli
{

enum class chip_e
{
  lmk = RFCLK_LMK,
  lmx1 = RFCLK_LMX2594_1,
  lmx2 = RFCLK_LMX2594_2,
};

auto chip_name(chip_e c) -> const char*;
auto chip_from_string(std::string_view s) -> std::optional<chip_e>;

struct rfclk_error_t : std::runtime_error
{
  explicit rfclk_error_t(const std::string& what) : std::runtime_error(what)
  {
  }
};

class clock_controller_t
{
public:
  // Functions
  explicit clock_controller_t(unsigned gpio_id);

  auto write_reg(chip_e chip, unsigned address, unsigned data) -> void;
  auto read_reg(chip_e chip, unsigned address) -> unsigned;

  auto write_raw(chip_e chip, std::uint32_t word) -> void;
  auto read_raw(chip_e chip, std::uint32_t word) -> std::uint32_t;

  auto set_one(chip_e chip, unsigned config_id) -> void;
  auto set_all(unsigned lmk_config_id, unsigned lmx1_config_id, unsigned lmx2_config_id) -> void;

  auto lmk_pll1_locked() -> bool;
  auto lmk_pll2_locked() -> bool;
  auto lmx_locked(chip_e lmx_chip) -> bool;

private:
  // Variables
  unsigned m_gpio_id;
};

} // namespace rfcli
