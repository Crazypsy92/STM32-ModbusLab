#ifndef MODBUS_TEST_H
#define MODBUS_TEST_H

#include <stdint.h>

/* Scripted master test counters. Exposed so SWD can read the result even when
 * the USART is occupied by the Modbus bus itself. */
extern volatile uint32_t g_mbtest_step;
extern volatile uint32_t g_mbtest_pass;
extern volatile uint32_t g_mbtest_fail;
extern volatile uint32_t g_mbtest_skip;
extern volatile uint32_t g_mbtest_last_result;
extern volatile uint32_t g_mbtest_fail_mask;
extern volatile uint32_t g_mbtest_done;

/* Stage 4 anti-tearing stress run (runs after the 21 scripted steps in UART
 * mode). torn should stay 0; crossings proves the counter really carried. */
extern volatile uint32_t g_mbstress_reads;
extern volatile uint32_t g_mbstress_errors;
extern volatile uint32_t g_mbstress_torn;
extern volatile uint32_t g_mbstress_crossings;
extern volatile uint32_t g_mbstress_done;
extern volatile uint32_t g_mbstress_last;

void MbTest_Init(void);
void MbTest_Poll(void);

#endif
