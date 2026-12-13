/**
 * @file modbus_wdg.h
 * @brief IWDG bring-up, reset-cause latch and main-loop feed.
 *
 * Order matters on boot: MbWdg_LatchResetCause() must run before any code
 * clears RCC->CSR (RMVF). It snapshots the raw CSR, maps the flags to the
 * HR0x1F wire format, increments the IWDG reset tally kept in BKP_DR1 (which
 * survives a system reset while VDD stays present) and only then clears RMVF.
 */
#ifndef MODBUS_WDG_H
#define MODBUS_WDG_H

#include <stdint.h>

typedef struct {
    uint32_t csr;         /* raw RCC->CSR before RMVF */
    uint32_t flags;       /* MB_RST_* bit mask (HR0x1F wire format) */
    uint32_t iwdg_total;  /* IWDG resets seen since the backup domain reset */
} MbResetInfo;

extern MbResetInfo g_mb_reset;

/* Must be called early in main(), after the PWR clock is enabled and before
 * app init clears/uses RCC->CSR. */
void MbWdg_LatchResetCause(void);

/* Copy the latched reset cause into g_mb_stats (call after MbStats_Reset). */
void MbWdg_PublishResetStats(void);

/* Configure and start the IWDG. nominal_ms is clamped to the LSI-supported
 * range; returns the actual timeout in milliseconds (0 = not started). */
uint32_t MbWdg_Start(uint32_t nominal_ms);

/* Feed the watchdog. Only main-loop code calls this; the UART IRQ path never
 * feeds, so a stuck main loop is detected even while interrupts keep firing. */
void MbWdg_Feed(void);

/* Configure DBGMCU so halting the core under SWD does not run the IWDG. */
void MbWdg_FreezeOnHalt(void);

#endif /* MODBUS_WDG_H */
