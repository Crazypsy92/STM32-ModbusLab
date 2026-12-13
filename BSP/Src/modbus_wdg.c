#include "modbus_wdg.h"
#include "modbus.h"
#include "main.h"

#define WDG_KEY_START  0xCCCCu
#define WDG_KEY_FEED   0xAAAAu
#define WDG_KEY_UNLOCK 0x5555u

MbResetInfo g_mb_reset;

static uint32_t s_nominal_ms;

void MbWdg_LatchResetCause(void)
{
    uint32_t csr = RCC->CSR;
    uint32_t flags = 0u;

    if ((csr & RCC_CSR_PINRSTF) != 0u)
        flags |= MB_RST_PIN;
    if ((csr & RCC_CSR_PORRSTF) != 0u)
        flags |= MB_RST_POR;
    if ((csr & RCC_CSR_SFTRSTF) != 0u)
        flags |= MB_RST_SW;
    if ((csr & RCC_CSR_IWDGRSTF) != 0u)
        flags |= MB_RST_IWDG;
    if ((csr & RCC_CSR_WWDGRSTF) != 0u)
        flags |= MB_RST_WWDG;
    if ((csr & RCC_CSR_LPWRRSTF) != 0u)
        flags |= MB_RST_LPWR;

    g_mb_reset.csr = csr;
    g_mb_reset.flags = flags;

    /* BKP_DR1 survives a system reset as long as VDD is present. The high
     * byte is a marker so a blank/other value is treated as zero resets. */
    RCC->APB1ENR |= RCC_APB1ENR_PWREN | RCC_APB1ENR_BKPEN;
    PWR->CR |= PWR_CR_DBP;
    uint32_t tally = BKP->DR1;
    if ((tally & 0xFF00u) != 0x5A00u)
        tally = 0x5A00u;
    if ((flags & MB_RST_IWDG) != 0u && (tally & 0xFFu) < 0xFFu)
        tally++;
    BKP->DR1 = (uint16_t)tally;
    PWR->CR &= ~PWR_CR_DBP;
    g_mb_reset.iwdg_total = tally & 0xFFu;

    RCC->CSR |= RCC_CSR_RMVF;
}

void MbWdg_PublishResetStats(void)
{
    g_mb_stats.rst_csr = g_mb_reset.csr;
    g_mb_stats.rst_iwdg = (g_mb_reset.flags & MB_RST_IWDG) ? 1u : 0u;
    g_mb_stats.rst_por = (g_mb_reset.flags & MB_RST_POR) ? 1u : 0u;
    g_mb_stats.rst_pin = (g_mb_reset.flags & MB_RST_PIN) ? 1u : 0u;
    g_mb_stats.rst_sw = (g_mb_reset.flags & MB_RST_SW) ? 1u : 0u;
    g_mb_stats.rst_iwdg_total = g_mb_reset.iwdg_total;
    g_mb_stats.wdg_nominal_ms = s_nominal_ms;
}

void MbWdg_FreezeOnHalt(void)
{
    /* DBGMCU->CR bit 8: IWDG stopped when the core is halted by the debugger. */
    DBGMCU->CR |= DBGMCU_CR_DBG_IWDG_STOP;
}

void MbWdg_Feed(void)
{
    IWDG->KR = WDG_KEY_FEED;
}

uint32_t MbWdg_Start(uint32_t nominal_ms)
{
    static const uint16_t prescaler[7] = {4u, 8u, 16u, 32u, 64u, 128u, 256u};
    static const uint8_t pr_code[7] = {0u, 1u, 2u, 3u, 4u, 5u, 6u};
    const uint32_t lsi = 40000u;

    if (nominal_ms < 100u)
        nominal_ms = 100u;
    if (nominal_ms > 10000u)
        nominal_ms = 10000u;

    /* Pick the prescaler that keeps the reload closest to the requested
     * timeout without exceeding the 12-bit reload range. */
    uint32_t best_pr = 4u;
    uint32_t best_reload = 0u;
    uint32_t best_err = 0xFFFFFFFFu;
    for (uint32_t i = 0u; i < 7u; ++i) {
        uint32_t reload = (nominal_ms * lsi) / (1000u * prescaler[i]);
        if (reload < 1u)
            reload = 1u;
        if (reload > 4096u)
            continue;
        uint32_t actual = (reload * prescaler[i] * 1000u) / lsi;
        uint32_t err = (actual > nominal_ms) ? actual - nominal_ms
                                             : nominal_ms - actual;
        if (err < best_err) {
            best_err = err;
            best_pr = pr_code[i];
            best_reload = reload;
        }
    }
    if (best_reload == 0u) {
        best_pr = 6u;
        best_reload = 4096u;
    }

    MbWdg_FreezeOnHalt();
    /* Start first: the IWDG forces the LSI on, and PVU/RVU only clear once
     * the LSI is running. Waiting for them before KR=0xCCCC hangs forever. */
    IWDG->KR = WDG_KEY_START;
    IWDG->KR = WDG_KEY_UNLOCK;
    IWDG->PR = best_pr;
    IWDG->RLR = best_reload - 1u;   /* timeout = (RLR+1) * presc / LSI */
    while ((IWDG->SR & (IWDG_SR_PVU | IWDG_SR_RVU)) != 0u)
        ;
    IWDG->KR = WDG_KEY_FEED;

    /* Prescaler table values indexed by PR code. */
    static const uint16_t div_by_code[8] = {4u, 8u, 16u, 32u, 64u, 128u, 256u, 256u};
    s_nominal_ms = (best_reload * div_by_code[best_pr] * 1000u) / lsi;
    return s_nominal_ms;
}
