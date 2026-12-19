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

/** @brief MbResetInfo. */
typedef struct {
    /** @brief Operation.
     */
    uint32_t csr; /* raw RCC->CSR before RMVF */
    /** @brief format.
     * @param[in] format 参数。
     * @return 执行结果。
     */
    uint32_t flags; /* MB_RST_* bit mask (HR0x1F wire format) */
    /** @brief Operation.
     */
    uint32_t iwdg_total; /* IWDG resets seen since the backup domain reset */
} MbResetInfo;

/** @brief Operation.
 */
extern MbResetInfo g_mb_reset;

/* Must be called early in main(), after the PWR clock is enabled and before
 * app init clears/uses RCC->CSR. */
/** @brief 在 main() 早期锁存复位原因。 */
void MbWdg_LatchResetCause(void);

/* Copy the latched reset cause into g_mb_stats (call after MbStats_Reset). */
/** @brief 将锁存的复位原因发布到统计区。 */
void MbWdg_PublishResetStats(void);

/* Configure and start the IWDG. nominal_ms is clamped to the LSI-supported
 * range; returns the actual timeout in milliseconds (0 = not started). */
/** @brief nominal_ms.
 * @param[in] nominal_ms 参数。
 * @return 执行结果。
 */
uint32_t MbWdg_Start(uint32_t nominal_ms);

/* Feed the watchdog. Only main-loop code calls this; the UART IRQ path never
 * feeds, so a stuck main loop is detected even while interrupts keep firing. */
/** @brief 主循环喂狗（中断路径禁止调用）。 */
void MbWdg_Feed(void);

/* Configure DBGMCU so halting the core under SWD does not run the IWDG. */
/** @brief 配置 DBGMCU，使 SWD 暂停内核时冻结 IWDG。 */
void MbWdg_FreezeOnHalt(void);

#endif /* MODBUS_WDG_H */
