#include "rfcli/clock_controller.hpp"

#include <utility>

namespace rfcli
{

namespace
{

auto pack_lmk_word(unsigned address13, unsigned data8) -> std::uint32_t
{
  std::uint32_t word = 0;
  word |= (static_cast<std::uint32_t>(address13) & 0x1FFFu) << 8;
  word |= static_cast<std::uint32_t>(data8) & 0xFFu;
  return word;
}

auto pack_lmx_word(unsigned address7, unsigned data16) -> std::uint32_t
{
  std::uint32_t word = 0;
  word |= (static_cast<std::uint32_t>(address7) & 0x7Fu) << 16;
  word |= static_cast<std::uint32_t>(data16) & 0xFFFFu;
  return word;
}

} // namespace

auto chip_name(chip_e c) -> const char*
{
  switch (c)
  {
  case chip_e::lmk:
    return "lmk";
  case chip_e::lmx1:
    return "lmx1";
  case chip_e::lmx2:
    return "lmx2";
  }
  std::unreachable();
}

auto chip_from_string(const std::string& s) -> std::optional<chip_e>
{
  if (s == "lmk")
  {
    return chip_e::lmk;
  }
  if (s == "lmx1")
  {
    return chip_e::lmx1;
  }
  if (s == "lmx2")
  {
    return chip_e::lmx2;
  }
  return std::nullopt;
}

clock_controller_t::clock_controller_t(unsigned gpio_id)
  : m_gpio_id(gpio_id)
{
  if (XRFClk_Init(m_gpio_id) != XST_SUCCESS)
  {
    throw rfclk_error_t(
      "XRFClk_Init(" + std::to_string(m_gpio_id) +
      ") failed - check the GPIO id against your bitstream's "
      "axi_gpio_spi_mux base address (see README.md), and that "
      "/dev/i2c-1 and the i2c2spi bridge device are present and "
      "this process has permission to open them.");
  }
}

auto clock_controller_t::write_reg(chip_e chip, unsigned address, unsigned data) -> void
{
  std::uint32_t word = (chip == chip_e::lmk) ? pack_lmk_word(address, data) : pack_lmx_word(address, data);
  write_raw(chip, word);
}

auto clock_controller_t::read_reg(chip_e chip, unsigned address) -> unsigned
{
  std::uint32_t word = (chip == chip_e::lmk) ? pack_lmk_word(address, 0) : pack_lmx_word(address, 0);
  std::uint32_t result = read_raw(chip, word);
  return (chip == chip_e::lmk) ? (result & 0xFFu) : (result & 0xFFFFu);
}

auto clock_controller_t::write_raw(chip_e chip, std::uint32_t word) -> void
{
  if (XRFClk_WriteReg(std::to_underlying(chip), word) != XST_SUCCESS)
  {
    throw rfclk_error_t(std::string("XRFClk_WriteReg failed for ") + chip_name(chip));
  }
}

auto clock_controller_t::read_raw(chip_e chip, std::uint32_t word) -> std::uint32_t
{
  std::uint32_t data = word;
  if (XRFClk_ReadReg(std::to_underlying(chip), &data) != XST_SUCCESS)
  {
    throw rfclk_error_t(std::string("XRFClk_ReadReg failed for ") + chip_name(chip));
  }
  return data;
}

auto clock_controller_t::set_one(chip_e chip, unsigned config_id) -> void
{
  if (XRFClk_SetConfigOnOneChipFromConfigId(std::to_underlying(chip), config_id) != XST_SUCCESS)
  {
    throw rfclk_error_t("failed to set config " + std::to_string(config_id) + " on " + chip_name(chip));
  }
}

auto clock_controller_t::set_all(unsigned lmk_config_id, unsigned lmx1_config_id, unsigned lmx2_config_id) -> void
{
  if (XRFClk_SetConfigOnAllChipsFromConfigId(lmk_config_id, lmx1_config_id, lmx2_config_id) != XST_SUCCESS)
  {
    throw rfclk_error_t("failed to set config on all chips (lmk=" + std::to_string(lmk_config_id) +
                        " lmx1=" + std::to_string(lmx1_config_id) + " lmx2=" + std::to_string(lmx2_config_id) + ")");
  }
}

auto clock_controller_t::lmk_pll1_locked() -> bool
{
  return (read_reg(chip_e::lmk, 0x182) & 0x1u) != 0;
}

auto clock_controller_t::lmk_pll2_locked() -> bool
{
  return (read_reg(chip_e::lmk, 0x183) & 0x1u) != 0;
}

auto clock_controller_t::lmx_locked(chip_e lmx_chip) -> bool
{
  unsigned data = read_reg(lmx_chip, 110);
  unsigned rb_ld_vtune = (data >> 9) & 0x3u;
  return rb_ld_vtune == 0b10u;
}

} // namespace rfcli
