#include <array>
#include <cstdint>
#include <print>
#include <unordered_map>

extern "C"
{

#ifndef XST_SUCCESS
#define XST_SUCCESS 0
#endif
#ifndef XST_FAILURE
#define XST_FAILURE 1
#endif

namespace
{

struct chip_state_t
{
  bool configured = false;
  std::unordered_map<std::uint32_t, std::uint32_t> regs;
};

std::array<chip_state_t, 3> g_chips;
bool g_initialized = false;

} // namespace

unsigned XRFClk_Init(unsigned GpioId)
{
  std::println(stderr, "[mock xrfclk] init (gpio={}, ignored by the mock backend)", GpioId);
  g_initialized = true;
  return XST_SUCCESS;
}

unsigned XRFClk_WriteReg(unsigned ChipId, unsigned Data)
{
  if (not g_initialized or ChipId >= g_chips.size())
  {
    return XST_FAILURE;
  }
  std::uint32_t addr = (ChipId == 0) ? ((Data >> 8) & 0x1FFFu) : ((Data >> 16) & 0x7Fu);
  g_chips[ChipId].regs[addr] = Data;
  return XST_SUCCESS;
}

unsigned XRFClk_ReadReg(unsigned ChipId, unsigned* Data)
{
  if (not g_initialized or ChipId >= g_chips.size() or Data == nullptr)
  {
    return XST_FAILURE;
  }

  std::uint32_t addr = (ChipId == 0) ? ((*Data >> 8) & 0x1FFFu) : ((*Data >> 16) & 0x7Fu);

  if (ChipId == 0 and (addr == 0x182 or addr == 0x183))
  {
    *Data = g_chips[ChipId].configured ? 0x1u : 0x0u;
    return XST_SUCCESS;
  }
  if (ChipId != 0 and addr == 110)
  {
    *Data = g_chips[ChipId].configured ? (0b10u << 9) : (0b11u << 9);
    return XST_SUCCESS;
  }

  auto it = g_chips[ChipId].regs.find(addr);
  *Data = (it != g_chips[ChipId].regs.end()) ? it->second : 0u;
  return XST_SUCCESS;
}

unsigned XRFClk_SetConfigOnOneChipFromConfigId(unsigned ChipId, unsigned ConfigId)
{
  if (not g_initialized or ChipId >= g_chips.size())
  {
    return XST_FAILURE;
  }
  std::println(stderr, "[mock xrfclk] set chip {} to config id {}", ChipId, ConfigId);
  g_chips[ChipId].configured = true;
  return XST_SUCCESS;
}

unsigned XRFClk_SetConfigOnAllChipsFromConfigId(unsigned ConfigIdLmk, unsigned ConfigIdLmx1, unsigned ConfigIdLmx2)
{
  if (not g_initialized)
  {
    return XST_FAILURE;
  }
  std::println(stderr, "[mock xrfclk] set all: lmk={} lmx1={} lmx2={}", ConfigIdLmk, ConfigIdLmx1, ConfigIdLmx2);
  for (auto& chip : g_chips)
  {
    chip.configured = true;
  }
  return XST_SUCCESS;
}

} // extern "C"
