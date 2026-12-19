#include "modbus_port.h"
#include "main.h"

/* Register-level USART2/TIM3 port on PA2 (TX) / PA3 (RX).
 *
 * The RS485 transceiver is an automatic-direction module: it derives DE from
 * the DI line itself, so the MCU drives no direction pin at all. An earlier
 * revision used USART1 PA9/PA10 plus PA8 as manual DE; both are retired so the
 * lab has exactly one bus channel.
 *
 * The trimmed LL package in this project does not ship USART/TIM LL headers,
 * so the few registers used are accessed directly. The frame engine itself is
 * the previously verified one; only the peripheral instance, the APB clock and
 * the removal of the DE pin are new. */
#define UART_ERRORS   (USART_SR_PE | USART_SR_FE | USART_SR_NE | USART_SR_ORE)
#define CYCLES_PER_US 72u
#define APB1_HZ       36000000u

static volatile uint8_t rx[MB_RTU_MAX_ADU], ready[MB_RTU_MAX_ADU];
static volatile uint16_t rx_len, ready_len;
static volatile uint8_t active, invalid;
static volatile uint32_t last_cycle, errors;
static volatile uint32_t s_baud;
static volatile uint32_t s_t15_us, s_t35_us;
static uint32_t s_us_cycles_rem, s_us_accum, s_us_last_cycles;

static uint8_t tx_buf[MB_RTU_MAX_ADU];
static volatile uint16_t tx_len, tx_pos;
static volatile uint8_t tx_active;

static void timing_set(uint32_t baud) {
    uint32_t t15, t35;
    Mb_TimingForBaud(baud, &t15, &t35);
    s_t15_us = t15;
    s_t35_us = t35;
}

static void hw_config(uint32_t baud) {
    USART2->CR1 = 0u;
    USART2->CR2 = 0u;
    USART2->CR3 = USART_CR3_EIE;
    USART2->BRR = (APB1_HZ + baud / 2u) / baud;
    (void)USART2->SR;
    (void)USART2->DR;

    timing_set(baud);
    TIM3->CR1 = 0u;
    TIM3->PSC = 71u; /* 72 MHz timer clock / 72 = 1 MHz */
    TIM3->ARR = (uint16_t)(s_t35_us - 1u);
    TIM3->EGR = TIM_EGR_UG;
    TIM3->SR = 0u;
    TIM3->DIER = TIM_DIER_UIE;

    /* STM32F1: M=1 with PCE=1 selects 8 payload bits plus even parity. */
    USART2->CR1 = USART_CR1_UE | USART_CR1_M | USART_CR1_PCE | USART_CR1_PEIE | USART_CR1_RE |
                  USART_CR1_TE | USART_CR1_RXNEIE;
}

void MbPort_Init(void) {
    LL_APB2_GRP1_EnableClock(LL_APB2_GRP1_PERIPH_GPIOA);
    LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_USART2);
    LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_TIM3);

    /* PA2 = USART2_TX alternate push-pull. PA3 = USART2_RX input with pull-up
     * so an unpowered/disconnected auto-direction module leaves a defined
     * idle-high line instead of a floating pin. */
    LL_GPIO_SetPinMode(GPIOA, LL_GPIO_PIN_2, LL_GPIO_MODE_ALTERNATE);
    LL_GPIO_SetPinOutputType(GPIOA, LL_GPIO_PIN_2, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinSpeed(GPIOA, LL_GPIO_PIN_2, LL_GPIO_SPEED_FREQ_HIGH);
    LL_GPIO_SetPinMode(GPIOA, LL_GPIO_PIN_3, LL_GPIO_MODE_INPUT);
    LL_GPIO_SetPinPull(GPIOA, LL_GPIO_PIN_3, LL_GPIO_PULL_UP);

    rx_len = ready_len = 0u;
    tx_len = tx_pos = 0u;
    active = invalid = tx_active = 0u;
    errors = 0u;
    last_cycle = 0u;
    s_baud = BSP_MODBUS_BAUD;
    s_us_cycles_rem = 0u;
    s_us_accum = 0u;
    s_us_last_cycles = DWT->CYCCNT;

    NVIC_SetPriority(USART2_IRQn, 5u);
    NVIC_SetPriority(TIM3_IRQn, 5u);
    NVIC_ClearPendingIRQ(USART2_IRQn);
    NVIC_ClearPendingIRQ(TIM3_IRQn);
    NVIC_EnableIRQ(USART2_IRQn);
    NVIC_EnableIRQ(TIM3_IRQn);
    hw_config(s_baud);
}

int MbPort_SetBaud(uint32_t baud) {
    if (baud < 1200u || baud > 1000000u)
        return 0;
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    if (tx_active || active || ready_len) {
        __set_PRIMASK(mask);
        return 0;
    }
    s_baud = baud;
    rx_len = ready_len = 0u;
    active = invalid = 0u;
    hw_config(baud);
    __set_PRIMASK(mask);
    return 1;
}

uint32_t MbPort_GetBaud(void) {
    return s_baud;
}

void MbPort_GetTiming(uint32_t *t15_us, uint32_t *t35_us) {
    if (t15_us != NULL)
        *t15_us = s_t15_us;
    if (t35_us != NULL)
        *t35_us = s_t35_us;
}

uint32_t MbPort_NowUs(void) {
    /* DWT->CYCCNT wraps every 2^32 cycles (~59.65 s at 72 MHz). Dividing the
     * raw counter and subtracting two quotients breaks across that wrap, which
     * showed up as a multi-second RTT outlier. Accumulate cycle deltas into a
     * monotonic microsecond counter instead; the sub-microsecond remainder is
     * carried so the clock does not drift. Called from main-loop context only. */
    uint32_t now = DWT->CYCCNT;
    uint32_t delta = now - s_us_last_cycles;
    s_us_last_cycles = now;
    uint32_t total = delta + s_us_cycles_rem;
    s_us_accum += total / CYCLES_PER_US;
    s_us_cycles_rem = total % CYCLES_PER_US;
    return s_us_accum;
}

static void timer_arm(void) {
    TIM3->CR1 = TIM_CR1_OPM;
    TIM3->CNT = 0u;
    TIM3->SR = 0u;
    TIM3->CR1 = TIM_CR1_OPM | TIM_CR1_CEN;
}

static void finish_rx(void) {
    if (!active)
        return;
    if (invalid || !rx_len || ready_len) {
        ++errors;
        if (invalid || rx_len)
            g_mb_stats.frame_errors++;
    } else {
        for (uint16_t i = 0u; i < rx_len; ++i)
            ready[i] = rx[i];
        ready_len = rx_len;
    }
    active = invalid = 0u;
    rx_len = 0u;
}

void MbPort_UartIrq(void) {
    uint32_t sr = USART2->SR;

    if (tx_active) {
        if ((USART2->CR1 & USART_CR1_TXEIE) != 0u && (sr & USART_SR_TXE) != 0u) {
            if (tx_pos < tx_len)
                USART2->DR = tx_buf[tx_pos++];
            if (tx_pos >= tx_len)
                USART2->CR1 = (USART2->CR1 & ~USART_CR1_TXEIE) | USART_CR1_TCIE;
        }
        if ((USART2->CR1 & USART_CR1_TCIE) != 0u && (USART2->SR & USART_SR_TC) != 0u) {
            USART2->CR1 &= ~USART_CR1_TCIE;
            tx_active = 0u;
            (void)USART2->SR;
            (void)USART2->DR;
            /* Re-open the receiver only after the final stop bit; the
             * auto-direction module has already released the bus. */
            USART2->CR1 |= USART_CR1_RE | USART_CR1_RXNEIE | USART_CR1_PEIE;
            USART2->CR3 |= USART_CR3_EIE;
        }
        return;
    }

    if (!(sr & (USART_SR_RXNE | UART_ERRORS)))
        return;
    uint8_t byte = (uint8_t)USART2->DR;
    uint32_t now = DWT->CYCCNT;
    if (active) {
        uint32_t elapsed = now - last_cycle;
        if (elapsed >= s_t35_us * CYCLES_PER_US)
            finish_rx();
        else if (elapsed > s_t15_us * CYCLES_PER_US) {
            invalid = 1u;
            g_mb_stats.t15_violations++;
        }
    }
    active = 1u;
    last_cycle = now;
    if ((sr & UART_ERRORS) != 0u) {
        invalid = 1u;
        g_mb_stats.uart_errors++;
    }
    if ((sr & USART_SR_RXNE) != 0u) {
        if (rx_len < MB_RTU_MAX_ADU)
            rx[rx_len++] = byte;
        else {
            invalid = 1u;
            g_mb_stats.rx_overflows++;
        }
    }
    timer_arm();
}

void MbPort_TimerIrq(void) {
    if ((TIM3->SR & TIM_SR_UIF) == 0u)
        return;
    TIM3->SR = 0u;
    if (tx_active)
        return;
    /* Same IRQ priority: service a pending byte before closing a frame. */
    if ((USART2->SR & (USART_SR_RXNE | UART_ERRORS)) != 0u) {
        MbPort_UartIrq();
        return;
    }
    finish_rx();
}

void MbPort_FlushRx(void) {
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    rx_len = 0u;
    ready_len = 0u;
    active = 0u;
    invalid = 0u;
    (void)USART2->SR;
    (void)USART2->DR;
    __set_PRIMASK(mask);
}

size_t MbPort_Receive(uint8_t frame[MB_RTU_MAX_ADU]) {
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    uint16_t n = ready_len;
    for (uint16_t i = 0u; i < n; ++i)
        frame[i] = ready[i];
    ready_len = 0u;
    __set_PRIMASK(mask);
    return n;
}

int MbPort_TxBusy(void) {
    return tx_active != 0u;
}

int MbPort_RxIdle(void) {
    return active == 0u && ready_len == 0u;
}

int MbPort_SendAsync(const uint8_t *frame, size_t len) {
    if (frame == NULL || len < MB_RTU_MIN_ADU || len > MB_RTU_MAX_ADU)
        return 0;
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    if (tx_active || active || ready_len || (USART2->SR & (USART_SR_RXNE | UART_ERRORS)) != 0u) {
        __set_PRIMASK(mask);
        return 0;
    }
    for (size_t i = 0u; i < len; ++i)
        tx_buf[i] = frame[i];
    tx_len = (uint16_t)len;
    tx_pos = 0u;
    tx_active = 1u;
    USART2->CR1 &= ~(USART_CR1_RE | USART_CR1_RXNEIE | USART_CR1_PEIE);
    USART2->CR3 &= ~USART_CR3_EIE;
    (void)USART2->SR;
    (void)USART2->DR;
    USART2->CR1 |= USART_CR1_TXEIE;
    g_mb_stats.port_tx_frames++;
    __set_PRIMASK(mask);
    return 1;
}

static void abort_tx(void) {
    USART2->CR1 &= ~(USART_CR1_TXEIE | USART_CR1_TCIE);
    USART2->CR1 &= ~USART_CR1_UE;
    tx_active = 0u;
    (void)USART2->SR;
    (void)USART2->DR;
    USART2->CR1 |= USART_CR1_UE | USART_CR1_RE | USART_CR1_RXNEIE | USART_CR1_PEIE;
    USART2->CR3 |= USART_CR3_EIE;
}

int MbPort_Send(const uint8_t *frame, size_t len) {
    if (!MbPort_SendAsync(frame, len))
        return 0;
    uint32_t need_us = (uint32_t)(((uint64_t)len * 11u * 1000000u) / s_baud) + 20000u;
    if (need_us < 30000u)
        need_us = 30000u;
    uint32_t start = DWT->CYCCNT;
    while (tx_active) {
        /* Unsigned wraparound delta is the intended elapsed-time compare and
         * need_us * CYCLES_PER_US cannot overflow (need_us <= ~2.4e6, x72 < 2^32). */
        // cppcheck-suppress unsignedLessThanZero
        if ((DWT->CYCCNT - start) > need_us * CYCLES_PER_US) {
            abort_tx();
            return 0;
        }
    }
    return 1;
}

uint32_t MbPort_TakeErrors(void) {
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    uint32_t count = errors;
    errors = 0u;
    __set_PRIMASK(mask);
    return count;
}
