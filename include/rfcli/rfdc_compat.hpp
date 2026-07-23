#pragma once

#if defined(__has_include)
#if __has_include(<xrfdc.h>)
#define RFCLI_HAVE_REAL_XRFDC_HEADER 1
#else
#define RFCLI_HAVE_REAL_XRFDC_HEADER 0
#endif
#else
#define RFCLI_HAVE_REAL_XRFDC_HEADER 0
#endif

#if RFCLI_HAVE_REAL_XRFDC_HEADER
extern "C"
{
#include <metal/init.h>
#include <xrfdc.h>
}
#endif
