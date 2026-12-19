#include "modbus_counter.h"
#include "main.h"

/* TIM4 update ISR drives this counter at 50 kHz. It is deliberately separate
 * from TIM3 (RTU frame gap) so the anti-tearing test keeps running while the
 * frame engine measures t1.5/t3.5. */
volatile uint32_t g_mb_counter;
volatile uint32_t g_mb_counter_updates;

void MbCounter_Reset(uint32_t seed) {
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    g_mb_counter = seed;
    g_mb_counter_updates = 0u;
    __set_PRIMASK(primask);
}

void MbCounter_Init(uint32_t seed) {
    LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_TIM4);

    g_mb_counter = seed;
    g_mb_counter_updates = 0u;

    TIM4->CR1 = 0u;
    TIM4->PSC = 71u;                                             /* 72 MHz / 72 = 1 MHz */
    TIM4->ARR = (uint16_t)((1000000u / MB_COUNTER_IRQ_HZ) - 1u); /* 19 */
    TIM4->EGR = TIM_EGR_UG;
    TIM4->SR = 0u;
    TIM4->DIER = TIM_DIER_UIE;

    NVIC_SetPriority(TIM4_IRQn, 6u); /* lower than USART2/TIM3 (5) */
    NVIC_ClearPendingIRQ(TIM4_IRQn);
    NVIC_EnableIRQ(TIM4_IRQn);
    TIM4->CR1 = TIM_CR1_CEN;
}

uint32_t MbCounter_Snapshot(void) {
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    uint32_t value = g_mb_counter; /* one aligned 32-bit load, IRQs masked */
    __set_PRIMASK(primask);
    return value;
}

uint32_t MbCounter_Updates(void) {
    return g_mb_counter_updates;
}

void MbCounter_TimerIrq(void) {
    if ((TIM4->SR & TIM_SR_UIF) == 0u)
        return;
    TIM4->SR = 0u;
    ++g_mb_counter; /* +1 per 20 us, carries every ~1.31 s */
    ++g_mb_counter_updates;
}
