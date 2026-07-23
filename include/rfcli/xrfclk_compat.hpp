#pragma once

#if defined(RFCLI_FORCE_FALLBACK_DECLS)
#define RFCLI_HAVE_REAL_XRFCLK_HEADER 0
#elif defined(__has_include)
#if __has_include(<xrfclk.h>)
#define RFCLI_HAVE_REAL_XRFCLK_HEADER 1
#else
#define RFCLI_HAVE_REAL_XRFCLK_HEADER 0
#endif
#else
#define RFCLI_HAVE_REAL_XRFCLK_HEADER 0
#endif

#if RFCLI_HAVE_REAL_XRFCLK_HEADER

extern "C"
{
#include <xrfclk.h>
}

#else

extern "C"
{

#ifndef XST_SUCCESS
#define XST_SUCCESS 0
#endif
#ifndef XST_FAILURE
#define XST_FAILURE 1
#endif

enum
{
  RFCLK_LMK = 0,
  RFCLK_LMX2594_1,
  RFCLK_LMX2594_2,
  RFCLK_CHIP_NUM
};

unsigned XRFClk_Init(unsigned GpioId);

unsigned XRFClk_WriteReg(unsigned ChipId, unsigned Data);
unsigned XRFClk_ReadReg(unsigned ChipId, unsigned* Data);

unsigned XRFClk_SetConfigOnOneChipFromConfigId(unsigned ChipId, unsigned ConfigId);
unsigned XRFClk_SetConfigOnAllChipsFromConfigId(unsigned ConfigIdLmk, unsigned ConfigIdLmx1, unsigned ConfigIdLmx2);

} // extern "C"

#endif // RFCLI_HAVE_REAL_XRFCLK_HEADER
