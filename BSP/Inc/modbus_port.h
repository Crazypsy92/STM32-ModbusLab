#ifndef MODBUS_PORT_H
#define MODBUS_PORT_H

#include "modbus.h"

/* USART2 PA2 TX / PA3 RX, 115200 8E1 by default; TIM3 1 MHz frame timer.
 * The transceiver is an automatic-direction RS485 module, so no DE//RE pin is
 * driven by the MCU (PA8 is not used). USART1 PA9/PA10 are retired from the
 * Modbus path.
 *
 * BSP_MODBUS_BAUD may be overridden from CMake; MbPort_SetBaud() changes it
 * at run time when the line is idle. */
#ifndef BSP_MODBUS_BAUD
#define BSP_MODBUS_BAUD 115200u
#endif

void MbPort_Init(void);
int MbPort_SetBaud(uint32_t baud);
uint32_t MbPort_GetBaud(void);
void MbPort_GetTiming(uint32_t *t15_us, uint32_t *t35_us); /* current thresholds */
uint32_t MbPort_NowUs(void);                               /* DWT cycle counter / 72 */
size_t MbPort_Receive(uint8_t frame[MB_RTU_MAX_ADU]);
void MbPort_FlushRx(void); /* master: drop stale/late bytes before a new TX */
int MbPort_Send(const uint8_t *frame, size_t len);      /* synchronous wrapper */
int MbPort_SendAsync(const uint8_t *frame, size_t len); /* non-blocking start */
int MbPort_TxBusy(void);
int MbPort_RxIdle(void); /* no partial frame and no queued frame */
uint32_t MbPort_TakeErrors(void);
void MbPort_UartIrq(void);
void MbPort_TimerIrq(void);
#endif
