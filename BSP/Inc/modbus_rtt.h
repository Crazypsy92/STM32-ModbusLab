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
#define MB_RTT_BINS             80u
#define MB_RTT_BIN0_WIDTH_US    100u
#define MB_RTT_BIN0_COUNT       64u
#define MB_RTT_BIN1_WIDTH_US    1000u
#define MB_RTT_BIN1_COUNT       8u
#define MB_RTT_BIN2_WIDTH_US    8000u
#define MB_RTT_BIN2_COUNT       8u

typedef struct {
    uint32_t samples;       /* valid RTT samples */
    uint32_t min_us;
    uint32_t max_us;
    uint32_t total_us;      /* 64-bit-safe over a long run at 32-bit wraps */
    uint32_t p50_us;        /* upper edge of the p50 bin */
    uint32_t p99_us;        /* upper edge of the p99 bin */
    uint32_t overflow;      /* samples >= 78400 us (last bin, counted)
                             * only used for diagnostics, never for min/max */
    uint32_t hist[MB_RTT_BINS];
} MbRttStats;

extern MbRttStats g_mb_rtt;

void MbRtt_Reset(MbRttStats *s);

/* Add one RTT sample in microseconds and refresh min/max/p50/p99. */
void MbRtt_Add(MbRttStats *s, uint32_t rtt_us);

/* Recompute p50/p99 from the histogram (also called by MbRtt_Add). */
void MbRtt_UpdatePercentiles(MbRttStats *s);

/* Bin index for a sample; exposed for host tests and tooling. */
uint32_t MbRtt_BinOf(uint32_t rtt_us);

/* Upper edge of a bin in microseconds (used for percentile reporting). */
uint32_t MbRtt_BinUpperUs(uint32_t bin);

#endif /* MODBUS_RTT_H */
