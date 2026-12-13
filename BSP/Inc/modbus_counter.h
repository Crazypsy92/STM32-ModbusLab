#ifndef MODBUS_COUNTER_H
#define MODBUS_COUNTER_H

#include <stdint.h>

/* 32-bit dynamic counter used by the Stage 4 anti-tearing test (MB-T5).
 *
 * TIM4 runs at 50 kHz (1 MHz timer clock / 20) and increments the counter in
 * its update ISR. The slave map exposes the value as HR6 (high word) and HR7
 * (low word); Mb_Process takes exactly one MbCounter_Snapshot() per request,
 * so a 16-bit register split can never mix two different 32-bit values.
 *
 * Seed 0x0000FF00 puts the first low-word carry 256 ticks (~5.12 ms) after
 * reset and then every 65536 ticks (~1.31 s), which is frequent enough for a
 * 2,000..10,000-read pressure run to observe real carries. */
#define MB_COUNTER_IRQ_HZ       50000u
#define MB_COUNTER_SEED_CARRY   0x0000FF00u

extern volatile uint32_t g_mb_counter;
extern volatile uint32_t g_mb_counter_updates;

void MbCounter_Init(uint32_t seed);
void MbCounter_Reset(uint32_t seed);
uint32_t MbCounter_Snapshot(void);
uint32_t MbCounter_Updates(void);
void MbCounter_TimerIrq(void);

#endif /* MODBUS_COUNTER_H */
