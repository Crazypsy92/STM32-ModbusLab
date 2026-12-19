/**
 * @file modbus_rtt.h
 * @brief Pure-C microsecond round-trip-time histogram for the Modbus master.
 *
 * The master measures one RTT per completed unicast transaction: from the end
 * of the request transmission to the complete response frame (t3.5 close).
 * Samples are accumulated in a fixed 80-bin histogram with uint32_t counters,
 * so a multi-hour run cannot saturate the tally. p50/p99 are read out of the
 * histogram; the bin widths are documented below.
 *
 * No STM32 header is included: this file is shared by the firmware and the
 * host test suite.
 */
#ifndef MODBUS_RTT_H
#define MODBUS_RTT_H

#include <stdint.h>

/*
 * Histogram layout (all bins are half-open [lo, hi)):
 *   bins  0..63 :   100 us wide,     0 ..  6400 us  (115200 baud range)
 *   bins 64..71 :  1000 us wide,  6400 .. 14400 us  (9600 baud range)
 *   bins 72..79 :  8000 us wide, 14400 .. 78400 us  (timeouts / loaded bus)
 * Values >= 78400 us land in bin 79 and set the overflow counter.
 */
/** @brief MB_RTT_BINS. */
#define MB_RTT_BINS 80u
/** @brief MB_RTT_BIN0_WIDTH_US. */
#define MB_RTT_BIN0_WIDTH_US 100u
/** @brief MB_RTT_BIN0_COUNT. */
#define MB_RTT_BIN0_COUNT 64u
/** @brief MB_RTT_BIN1_WIDTH_US. */
#define MB_RTT_BIN1_WIDTH_US 1000u
/** @brief MB_RTT_BIN1_COUNT. */
#define MB_RTT_BIN1_COUNT 8u
/** @brief MB_RTT_BIN2_WIDTH_US. */
#define MB_RTT_BIN2_WIDTH_US 8000u
/** @brief MB_RTT_BIN2_COUNT. */
#define MB_RTT_BIN2_COUNT 8u

/** @brief MbRttStats. */
typedef struct {
    /** @brief Operation.
     */
    uint32_t samples; /* valid RTT samples */
    /** @brief Operation.
     */
    uint32_t min_us;
    /** @brief Operation.
     */
    uint32_t max_us;
    /** @brief Operation.
     */
    uint32_t total_us; /* 64-bit-safe over a long run at 32-bit wraps */
    /** @brief Operation.
     */
    uint32_t p50_us; /* upper edge of the p50 bin */
    /** @brief Operation.
     */
    uint32_t p99_us; /* upper edge of the p99 bin */
    /** @brief Operation.
     * @param[in] bin 参数。
     * @param[in] counted 参数。
     * @return 执行结果。
     */
    uint32_t overflow; /* samples >= 78400 us (last bin, counted)
                        * only used for diagnostics, never for min/max */
    /** @brief Operation.
     */
    uint32_t hist[MB_RTT_BINS];
} MbRttStats;

/** @brief Operation.
 */
extern MbRttStats g_mb_rtt;

/** @brief s.
 * @param[in] s 参数。
 */
void MbRtt_Reset(MbRttStats *s);

/* Add one RTT sample in microseconds and refresh min/max/p50/p99. */
/** @brief Operation.
 * @param[in] s 参数。
 * @param[in] rtt_us 参数。
 */
void MbRtt_Add(MbRttStats *s, uint32_t rtt_us);

/* Recompute p50/p99 from the histogram (also called by MbRtt_Add). */
/** @brief s.
 * @param[in] s 参数。
 */
void MbRtt_UpdatePercentiles(MbRttStats *s);

/* Bin index for a sample; exposed for host tests and tooling. */
/** @brief rtt_us.
 * @param[in] rtt_us 参数。
 * @return 执行结果。
 */
uint32_t MbRtt_BinOf(uint32_t rtt_us);

/* Upper edge of a bin in microseconds (used for percentile reporting). */
/** @brief bin.
 * @param[in] bin 参数。
 * @return 执行结果。
 */
uint32_t MbRtt_BinUpperUs(uint32_t bin);

#endif /* MODBUS_RTT_H */
