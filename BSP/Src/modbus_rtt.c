#include "modbus_rtt.h"

#include <string.h>

MbRttStats g_mb_rtt;

void MbRtt_Reset(MbRttStats *s) {
    if (s != NULL)
        memset((void *)s, 0, sizeof(*s));
}

uint32_t MbRtt_BinOf(uint32_t rtt_us) {
    if (rtt_us < MB_RTT_BIN0_WIDTH_US * MB_RTT_BIN0_COUNT)
        return rtt_us / MB_RTT_BIN0_WIDTH_US;
    if (rtt_us <
        MB_RTT_BIN0_WIDTH_US * MB_RTT_BIN0_COUNT + MB_RTT_BIN1_WIDTH_US * MB_RTT_BIN1_COUNT) {
        return MB_RTT_BIN0_COUNT +
               (rtt_us - MB_RTT_BIN0_WIDTH_US * MB_RTT_BIN0_COUNT) / MB_RTT_BIN1_WIDTH_US;
    }
    if (rtt_us < MB_RTT_BIN0_WIDTH_US * MB_RTT_BIN0_COUNT +
                     MB_RTT_BIN1_WIDTH_US * MB_RTT_BIN1_COUNT +
                     MB_RTT_BIN2_WIDTH_US * MB_RTT_BIN2_COUNT) {
        return MB_RTT_BIN0_COUNT + MB_RTT_BIN1_COUNT +
               (rtt_us - MB_RTT_BIN0_WIDTH_US * MB_RTT_BIN0_COUNT -
                MB_RTT_BIN1_WIDTH_US * MB_RTT_BIN1_COUNT) /
                   MB_RTT_BIN2_WIDTH_US;
    }
    return MB_RTT_BINS - 1u;
}

uint32_t MbRtt_BinUpperUs(uint32_t bin) {
    if (bin < MB_RTT_BIN0_COUNT)
        return (bin + 1u) * MB_RTT_BIN0_WIDTH_US;
    if (bin < MB_RTT_BIN0_COUNT + MB_RTT_BIN1_COUNT) {
        return MB_RTT_BIN0_WIDTH_US * MB_RTT_BIN0_COUNT +
               (bin - MB_RTT_BIN0_COUNT + 1u) * MB_RTT_BIN1_WIDTH_US;
    }
    if (bin < MB_RTT_BINS) {
        return MB_RTT_BIN0_WIDTH_US * MB_RTT_BIN0_COUNT + MB_RTT_BIN1_WIDTH_US * MB_RTT_BIN1_COUNT +
               (bin - MB_RTT_BIN0_COUNT - MB_RTT_BIN1_COUNT + 1u) * MB_RTT_BIN2_WIDTH_US;
    }
    return MB_RTT_BINS;
}

void MbRtt_UpdatePercentiles(MbRttStats *s) {
    if (s == NULL || s->samples == 0u) {
        if (s != NULL) {
            s->p50_us = 0u;
            s->p99_us = 0u;
        }
        return;
    }

    /* Integer cumulative walk. p50 is the 50th percentile of the samples,
     * rounded up so a 1-sample run reports that sample. */
    uint32_t p50_rank = (s->samples + 1u) / 2u;
    uint32_t p99_rank = (s->samples * 99u + 99u) / 100u;
    if (p99_rank == 0u)
        p99_rank = 1u;
    if (p99_rank > s->samples)
        p99_rank = s->samples;

    uint32_t cumulative = 0u;
    uint32_t p50 = MbRtt_BinUpperUs(MB_RTT_BINS - 1u);
    uint32_t p99 = p50;
    int have50 = 0;

    for (uint32_t b = 0u; b < MB_RTT_BINS; ++b) {
        cumulative += s->hist[b];
        if (!have50 && cumulative >= p50_rank) {
            p50 = (b == MB_RTT_BINS - 1u && s->max_us > MbRtt_BinUpperUs(b)) ? s->max_us
                                                                             : MbRtt_BinUpperUs(b);
            have50 = 1;
        }
        if (cumulative >= p99_rank) {
            p99 = (b == MB_RTT_BINS - 1u && s->max_us > MbRtt_BinUpperUs(b)) ? s->max_us
                                                                             : MbRtt_BinUpperUs(b);
            break;
        }
    }
    s->p50_us = p50;
    s->p99_us = p99;
}

void MbRtt_Add(MbRttStats *s, uint32_t rtt_us) {
    if (s == NULL)
        return;

    if (s->samples == 0u || rtt_us < s->min_us)
        s->min_us = rtt_us;
    if (rtt_us > s->max_us)
        s->max_us = rtt_us;
    if (s->samples != 0xFFFFFFFFu)
        s->samples++;
    s->total_us += rtt_us;

    uint32_t bin = MbRtt_BinOf(rtt_us);
    if (s->hist[bin] != 0xFFFFFFFFu)
        s->hist[bin]++;
    if (rtt_us >= MB_RTT_BIN0_WIDTH_US * MB_RTT_BIN0_COUNT +
                      MB_RTT_BIN1_WIDTH_US * MB_RTT_BIN1_COUNT +
                      MB_RTT_BIN2_WIDTH_US * MB_RTT_BIN2_COUNT &&
        s->overflow != 0xFFFFFFFFu) {
        s->overflow++;
    }

    MbRtt_UpdatePercentiles(s);
}
