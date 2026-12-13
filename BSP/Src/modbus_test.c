#ifndef BSP_MODBUS_MASTER_TEST
#define BSP_MODBUS_MASTER_TEST 0
#endif
#ifndef BSP_MB_SCHED_TEST
#define BSP_MB_SCHED_TEST 0
#endif
#ifndef BSP_MB_STRESS_READS
#define BSP_MB_STRESS_READS 10000u
#endif

#if BSP_MODBUS_MASTER_TEST && !BSP_MB_SCHED_TEST

#include "modbus_test.h"
#include "modbus_codec.h"
#include "modbus_port.h"
#include "bsp_includes.h"

volatile uint32_t g_mbtest_step;
volatile uint32_t g_mbtest_pass;
volatile uint32_t g_mbtest_fail;
volatile uint32_t g_mbtest_skip;
volatile uint32_t g_mbtest_last_result;
volatile uint32_t g_mbtest_fail_mask;
volatile uint32_t g_mbtest_done;
volatile uint32_t g_mbstress_reads;
volatile uint32_t g_mbstress_errors;
volatile uint32_t g_mbstress_torn;
volatile uint32_t g_mbstress_crossings;
volatile uint32_t g_mbstress_done;
volatile uint32_t g_mbstress_last;

static MbMaster master;
static uint32_t next_at, ui_at;
static uint8_t running;
static uint32_t last_result;
static uint32_t step_phase;

#if BSP_MODBUS_LOOPBACK
static MbDevice loop_slave;
static uint8_t loop_req[MB_RTU_MAX_ADU], loop_rsp[MB_RTU_MAX_ADU];
static uint16_t loop_req_len, loop_rsp_len;
static uint8_t loop_pending, loop_answered;

static int loop_send(void *ctx, const uint8_t *adu, size_t len)
{
    (void)ctx;
    if (len > sizeof(loop_req))
        return -1;
    memcpy(loop_req, adu, len);
    loop_req_len = (uint16_t)len;
    loop_pending = 1u;
    loop_answered = 0u;
    /* A real bus delivers every ADU, including broadcasts that produce no
     * response, so process here rather than only when the master polls RX. */
    loop_rsp_len = (uint16_t)Mb_Process(&loop_slave, loop_req, loop_req_len,
                                        loop_rsp);
    return 0;
}

static int loop_tx_busy(void *ctx)
{
    (void)ctx;
    return 0;
}

static size_t loop_recv(void *ctx, uint8_t *buf, size_t cap)
{
    (void)ctx;
    if (!loop_pending || loop_answered)
        return 0u;
    loop_answered = 1u;
    if (!loop_rsp_len || loop_rsp_len > cap)
        return 0u;
    memcpy(buf, loop_rsp, loop_rsp_len);
    return loop_rsp_len;
}

static uint32_t loop_now(void *ctx)
{
    (void)ctx;
    return GetTick_ms();
}

static uint32_t loop_now_us(void *ctx)
{
    (void)ctx;
    return GetTick_ms() * 1000u;
}

static const MbTransport transport = {
    loop_send, loop_tx_busy, loop_recv, loop_now, loop_now_us
};
#else
static int uart_send(void *ctx, const uint8_t *adu, size_t len)
{
    (void)ctx;
    /* A timed-out or rejected transaction may have left a partial/late frame
     * in the port. Drop it before the next request, otherwise ready_len stays
     * set and every following SendAsync is refused (observed on the bench). */
    MbPort_FlushRx();
    return MbPort_SendAsync(adu, len) ? 0 : -1;
}

static int uart_tx_busy(void *ctx)
{
    (void)ctx;
    return MbPort_TxBusy();
}

static size_t uart_recv(void *ctx, uint8_t *buf, size_t cap)
{
    (void)ctx;
    if (cap < MB_RTU_MAX_ADU)
        return 0u;
    return MbPort_Receive(buf);
}

static uint32_t uart_now(void *ctx)
{
    (void)ctx;
    return GetTick_ms();
}

static uint32_t uart_now_us(void *ctx)
{
    (void)ctx;
    return MbPort_NowUs();
}

static const MbTransport transport = {
    uart_send, uart_tx_busy, uart_recv, uart_now, uart_now_us
};
#endif

static void show_line(uint8_t y, const char *text)
{
    memset(g_oled.DisplayBuf[y / 8], 0, sizeof(g_oled.DisplayBuf[0]));
    memset(g_oled.DisplayBuf[y / 8 + 1], 0, sizeof(g_oled.DisplayBuf[0]));
    OLED_ShowString(&g_oled, 0, y, (char *)text, OLED_8X16);
    OLED_UpdateArea(&g_oled, 0, y, 128, 16);
}

static uint16_t rd16(const uint8_t *p, unsigned index)
{
    return (uint16_t)(((uint16_t)p[2u * index] << 8) |
                      p[2u * index + 1u]);
}

static int reg_is(unsigned index, uint16_t value)
{
    return MbMaster_DataLen(&master) >= (uint16_t)(2u * (index + 1u)) &&
           rd16(MbMaster_Data(&master), index) == value;
}

static int result_is(int expected)
{
    return MbMaster_Result(&master) == expected;
}

static int exception_is(uint8_t code)
{
    return MbMaster_Result(&master) == MB_MRES_EXCEPTION &&
           MbMaster_ExceptionCode(&master) == code;
}

static void record(int ok)
{
    if (ok) {
        ++g_mbtest_pass;
    } else {
        ++g_mbtest_fail;
        if (g_mbtest_step < 32u)
            g_mbtest_fail_mask |= (uint32_t)1u << g_mbtest_step;
    }
    g_mbtest_last_result = (uint32_t)MbMaster_Result(&master);
}

enum {
    S_READ_INIT = 0,
    S_WRITE_HR,
    S_READ_HR20,
    S_COIL_ON,
    S_READ_COIL,
    S_READ_DI,
    S_READ_IR,
    S_WRITE_COILS,
    S_READ_COILS,
    S_WRITE_HRS,
    S_READ_HRS,
    S_EX_OUT_OF_MAP,
    S_EX_RO_WRITE,
    S_EX_HOLE_SPAN,
    S_EX_VALUE_UNCHANGED,
    S_EX_FC,
    S_BCAST,
    S_WRONG_UNIT,
    S_BAD_CRC,
    S_BYTE_ORDER,
    S_FAULT,
    S_COUNT
};

static const char *const step_names[S_COUNT] = {
    "read HR0..2", "write HR1=20", "read HR1=20", "coil0 on",
    "read coils", "read DI 0..3", "read IR 0..1", "write 8 coils",
    "read 8 coils", "write HR0..1", "read HR0..1",
    "ex02 out of map", "ex02 RO write", "ex02 hole span",
    "ex03 value kept", "ex01 bad FC", "bcast write/read",
    "other unit", "bad CRC", "4 byte orders", "ex04 set/clr"
};

#define STEP_FAIL     0
#define STEP_PASS     1
#define STEP_MORE     2

/* Forward declaration: a multi-phase step starts its own follow-up frame. */
static int start_step(uint32_t step, uint32_t phase);

static int next_phase(uint32_t step, uint32_t phase)
{
    step_phase = phase;
    return start_step(step, phase) ? STEP_MORE : STEP_FAIL;
}

static const uint32_t codec_values[3] = {
    0x12345678u,          /* uint32 pattern */
    0xFFED2979u,          /* int32 -1234567 */
    0xBFC00000u           /* float -1.5f */
};

static uint32_t codec_expect;

static int start_step(uint32_t step, uint32_t phase)
{
    static const uint16_t regs_2_25[2] = {2u, 25u};
    static const uint16_t regs_bad[2] = {0u, 0u};
    static const uint16_t regs_hole[3] = {1u, 2u, 3u};
    uint8_t packed = 0x5au;
    uint8_t raw[8];

    switch (step) {
    case S_READ_INIT:
        return MbMaster_Read(&master, 1u, MB_FC_READ_HOLDING,
                             MB_HR_ENABLE, 3u);
    case S_WRITE_HR:
        return MbMaster_WriteRegister(&master, 1u, MB_HR_PERIOD, 20u);
    case S_READ_HR20:
        return MbMaster_Read(&master, 1u, MB_FC_READ_HOLDING,
                             MB_HR_PERIOD, 1u);
    case S_COIL_ON:
        return MbMaster_WriteCoil(&master, 1u, 0u, 1);
    case S_READ_COIL:
        return MbMaster_Read(&master, 1u, MB_FC_READ_COILS, 0u, 8u);
    case S_READ_DI:
        return MbMaster_Read(&master, 1u, MB_FC_READ_DISCRETE, 0u, 4u);
    case S_READ_IR:
        return MbMaster_Read(&master, 1u, MB_FC_READ_INPUT, 0u, 2u);
    case S_WRITE_COILS:
        return MbMaster_WriteCoils(&master, 1u, 0u, 8u, &packed);
    case S_READ_COILS:
        return MbMaster_Read(&master, 1u, MB_FC_READ_COILS, 0u, 8u);
    case S_WRITE_HRS:
        return MbMaster_WriteRegisters(&master, 1u, MB_HR_ENABLE, 2u,
                                       regs_2_25);
    case S_READ_HRS:
        return MbMaster_Read(&master, 1u, MB_FC_READ_HOLDING,
                             MB_HR_ENABLE, 2u);
    case S_EX_OUT_OF_MAP:
        return MbMaster_Read(&master, 1u, MB_FC_READ_HOLDING, 16u, 1u);
    case S_EX_RO_WRITE:
        return MbMaster_WriteRegister(&master, 1u, MB_HR_COUNTER_HI, 0x1234u);
    case S_EX_HOLE_SPAN:
        return MbMaster_WriteRegisters(&master, 1u, MB_HR_COUNTER_LO, 3u,
                                       regs_hole);
    case S_EX_VALUE_UNCHANGED:
        if (phase == 0u)
            return MbMaster_WriteRegisters(&master, 1u, MB_HR_ENABLE, 2u,
                                           regs_bad);
        return MbMaster_Read(&master, 1u, MB_FC_READ_HOLDING,
                             MB_HR_ENABLE, 1u);
    case S_EX_FC:
        raw[0] = 1u;
        raw[1] = 0x41u;
        return MbMaster_StartRaw(&master, raw, Mb_AduFinish(raw, 2u), 1);
    case S_BCAST:
        if (phase == 0u)
            return MbMaster_WriteRegister(&master, 0u, MB_HR_PERIOD, 42u);
        return MbMaster_Read(&master, 1u, MB_FC_READ_HOLDING,
                             MB_HR_PERIOD, 1u);
    case S_WRONG_UNIT:
        if (phase == 0u)
            return MbMaster_WriteRegister(&master, 2u, MB_HR_PERIOD, 77u);
        return MbMaster_Read(&master, 1u, MB_FC_READ_HOLDING,
                             MB_HR_PERIOD, 1u);
    case S_BAD_CRC:
        if (phase == 0u) {
            raw[0] = 1u;
            raw[1] = MB_FC_READ_HOLDING;
            raw[2] = 0u;
            raw[3] = 1u;
            raw[4] = 0u;
            raw[5] = 1u;
            size_t len = Mb_AduFinish(raw, 6u);
            raw[len - 1u] ^= 0x01u;
            return MbMaster_StartRaw(&master, raw, len, 1);
        }
        return MbMaster_Read(&master, 1u, MB_FC_READ_HOLDING,
                             MB_HR_PERIOD, 1u);
    case S_BYTE_ORDER: {
        if (phase >= 24u)
            return 0;
        uint32_t combo = phase / 2u;
        MbByteOrder order = (MbByteOrder)(combo % 4u);
        uint32_t value = codec_values[combo / 4u];
        if ((phase & 1u) == 0u) {
            uint16_t regs[2];
            Mb_CodecPutU32Regs(order, value, regs);
            codec_expect = value;
            return MbMaster_WriteRegisters(&master, 1u, MB_HR_SCRATCH_HI,
                                           2u, regs);
        }
        return MbMaster_Read(&master, 1u, MB_FC_READ_HOLDING,
                             MB_HR_SCRATCH_HI, 2u);
    }
    case S_FAULT:
        if (phase == 0u)
            return MbMaster_WriteRegister(&master, 1u, MB_HR_CMD,
                                          MB_HR_CMD_FAULT_SET);
        if (phase == 1u)
            return MbMaster_Read(&master, 1u, MB_FC_READ_HOLDING,
                                 MB_HR_ENABLE, 1u);
        if (phase == 2u)
            return MbMaster_WriteRegister(&master, 1u, MB_HR_CMD,
                                          MB_HR_CMD_FAULT_CLEAR);
        return MbMaster_Read(&master, 1u, MB_FC_READ_HOLDING,
                             MB_HR_ENABLE, 1u);
    default:
        return 0;
    }
}

static int check_step(uint32_t step, uint32_t phase)
{
    switch (step) {
    case S_READ_INIT:
        return (result_is(MB_MRES_OK) && reg_is(0u, 1u) &&
                reg_is(1u, 10u) && reg_is(2u, 500u)) ? STEP_PASS : STEP_FAIL;
    case S_WRITE_HR:
        return result_is(MB_MRES_OK) ? STEP_PASS : STEP_FAIL;
    case S_READ_HR20:
        return (result_is(MB_MRES_OK) && reg_is(0u, 20u)) ? STEP_PASS
                                                          : STEP_FAIL;
    case S_COIL_ON:
        return result_is(MB_MRES_OK) ? STEP_PASS : STEP_FAIL;
    case S_READ_COIL:
        return (result_is(MB_MRES_OK) && MbMaster_DataLen(&master) >= 1u &&
                (MbMaster_Data(&master)[0] & 1u) == 1u) ? STEP_PASS
                                                        : STEP_FAIL;
    case S_READ_DI:
        return (result_is(MB_MRES_OK) && MbMaster_DataLen(&master) >= 1u)
                   ? STEP_PASS : STEP_FAIL;
    case S_READ_IR:
        return (result_is(MB_MRES_OK) && MbMaster_DataLen(&master) >= 4u)
                   ? STEP_PASS : STEP_FAIL;
    case S_WRITE_COILS:
        return result_is(MB_MRES_OK) ? STEP_PASS : STEP_FAIL;
    case S_READ_COILS:
        return (result_is(MB_MRES_OK) && MbMaster_DataLen(&master) >= 1u &&
                MbMaster_Data(&master)[0] == 0x5au) ? STEP_PASS : STEP_FAIL;
    case S_WRITE_HRS:
        return result_is(MB_MRES_OK) ? STEP_PASS : STEP_FAIL;
    case S_READ_HRS:
        return (result_is(MB_MRES_OK) && reg_is(0u, 2u) && reg_is(1u, 25u))
                   ? STEP_PASS : STEP_FAIL;
    case S_EX_OUT_OF_MAP:
        return exception_is(MB_EX_ILLEGAL_ADDRESS) ? STEP_PASS : STEP_FAIL;
    case S_EX_RO_WRITE:
        return exception_is(MB_EX_ILLEGAL_ADDRESS) ? STEP_PASS : STEP_FAIL;
    case S_EX_HOLE_SPAN:
        return exception_is(MB_EX_ILLEGAL_ADDRESS) ? STEP_PASS : STEP_FAIL;
    case S_EX_VALUE_UNCHANGED:
        if (phase == 0u) {
            if (!exception_is(MB_EX_ILLEGAL_VALUE))
                return STEP_FAIL;
            return next_phase(step, 1u);
        }
        return (result_is(MB_MRES_OK) && reg_is(0u, 2u)) ? STEP_PASS
                                                         : STEP_FAIL;
    case S_EX_FC:
        return exception_is(MB_EX_ILLEGAL_FUNCTION) ? STEP_PASS : STEP_FAIL;
    case S_BCAST:
        if (phase == 0u) {
            if (!result_is(MB_MRES_OK) || master.rsp_len != 0u)
                return STEP_FAIL;
            return next_phase(step, 1u);
        }
        return (result_is(MB_MRES_OK) && reg_is(0u, 42u)) ? STEP_PASS
                                                          : STEP_FAIL;
    case S_WRONG_UNIT:
        if (phase == 0u) {
            if (!result_is(MB_MRES_TIMEOUT))
                return STEP_FAIL;
            return next_phase(step, 1u);
        }
        return (result_is(MB_MRES_OK) && reg_is(0u, 42u)) ? STEP_PASS
                                                          : STEP_FAIL;
    case S_BAD_CRC:
        if (phase == 0u) {
            if (!result_is(MB_MRES_TIMEOUT))
                return STEP_FAIL;
            return next_phase(step, 1u);
        }
        return (result_is(MB_MRES_OK) && reg_is(0u, 42u)) ? STEP_PASS
                                                          : STEP_FAIL;
    case S_BYTE_ORDER: {
        uint32_t combo = phase / 2u;
        MbByteOrder order = (MbByteOrder)(combo % 4u);
        if ((phase & 1u) == 0u) {
            if (!result_is(MB_MRES_OK))
                return STEP_FAIL;
            return next_phase(step, phase + 1u);
        }
        if (!result_is(MB_MRES_OK) || MbMaster_DataLen(&master) < 4u) {
            g_mb_stats.codec_errors++;
            return STEP_FAIL;
        }
        uint32_t got = Mb_CodecGetU32Regs(
            order, rd16(MbMaster_Data(&master), 0u),
            rd16(MbMaster_Data(&master), 1u));
        if (got != codec_expect) {
            g_mb_stats.codec_errors++;
            return STEP_FAIL;
        }
        g_mb_stats.codec_roundtrips++;
        if (phase + 1u >= 24u)
            return STEP_PASS;
        return next_phase(step, phase + 1u);
    }
    case S_FAULT:
        if (phase == 0u) {
            if (!result_is(MB_MRES_OK))
                return STEP_FAIL;
            return next_phase(step, 1u);
        }
        if (phase == 1u) {
            if (!exception_is(MB_EX_DEVICE_FAILURE))
                return STEP_FAIL;
            return next_phase(step, 2u);
        }
        if (phase == 2u) {
            if (!result_is(MB_MRES_OK))
                return STEP_FAIL;
            return next_phase(step, 3u);
        }
        return (result_is(MB_MRES_OK) && reg_is(0u, 2u)) ? STEP_PASS
                                                         : STEP_FAIL;
    default:
        return STEP_FAIL;
    }
}

#if !BSP_MODBUS_LOOPBACK
static uint8_t stress_active;
static uint8_t stress_have_prev;
static uint32_t stress_prev;

static void stress_start(void)
{
    stress_active = 1u;
    stress_have_prev = 0u;
    stress_prev = 0u;
    g_mbstress_reads = 0u;
    g_mbstress_errors = 0u;
    g_mbstress_torn = 0u;
    g_mbstress_crossings = 0u;
    g_mbstress_done = 0u;
    g_mbstress_last = 0u;
    g_mb_stats.counter_reads = 0u;
    g_mb_stats.torn_reads = 0u;
    g_mb_stats.counter_crossings = 0u;
}

static void stress_check(void)
{
    g_mbstress_last = (uint32_t)MbMaster_Result(&master);
    if (!result_is(MB_MRES_OK) || MbMaster_DataLen(&master) < 4u) {
        ++g_mbstress_errors;
    } else {
        uint32_t v = ((uint32_t)rd16(MbMaster_Data(&master), 0u) << 16) |
                     rd16(MbMaster_Data(&master), 1u);
        if (stress_have_prev) {
            if (v < stress_prev) {
                ++g_mbstress_torn;
            } else if (((uint16_t)(v & 0xffffu)) <
                       ((uint16_t)(stress_prev & 0xffffu))) {
                ++g_mbstress_crossings;
            }
        }
        stress_prev = v;
        stress_have_prev = 1u;
        ++g_mbstress_reads;
        ++g_mb_stats.counter_reads;
        if (g_mbstress_reads >= (uint32_t)BSP_MB_STRESS_READS)
            g_mbstress_done = 1u;
    }
    g_mb_stats.torn_reads = g_mbstress_torn;
    g_mb_stats.counter_crossings = g_mbstress_crossings;
}
#endif

static void ui_refresh(uint32_t now, int force)
{
    if (!force && now - ui_at < 250u)
        return;
    ui_at = now;
    char line[24];
    if (g_mbtest_done) {
        show_line(0, "MB TEST DONE");
        snprintf(line, sizeof(line), "PASS %lu FAIL %lu",
                 (unsigned long)g_mbtest_pass, (unsigned long)g_mbtest_fail);
        show_line(16, line);
        snprintf(line, sizeof(line), "SKIP %lu",
                 (unsigned long)g_mbtest_skip);
        show_line(32, line);
#if BSP_MODBUS_LOOPBACK
        snprintf(line, sizeof(line), "RES %lu",
                 (unsigned long)last_result);
#else
        snprintf(line, sizeof(line), "T%lu/%lu C%lu",
                 (unsigned long)g_mbstress_torn,
                 (unsigned long)g_mbstress_reads,
                 (unsigned long)g_mbstress_crossings);
#endif
        show_line(48, line);
        return;
    }
    show_line(0, "MB MASTER TEST");
#if !BSP_MODBUS_LOOPBACK
    if (stress_active) {
        snprintf(line, sizeof(line), "STRESS %lu/%u",
                 (unsigned long)g_mbstress_reads, (unsigned)BSP_MB_STRESS_READS);
        show_line(16, line);
        snprintf(line, sizeof(line), "TORN %lu ERR %lu",
                 (unsigned long)g_mbstress_torn,
                 (unsigned long)g_mbstress_errors);
        show_line(32, line);
        snprintf(line, sizeof(line), "CROSS %lu",
                 (unsigned long)g_mbstress_crossings);
        show_line(48, line);
        return;
    }
#endif
    snprintf(line, sizeof(line), "STEP %lu/%u",
             (unsigned long)(g_mbtest_step + 1u), (unsigned)S_COUNT);
    show_line(16, line);
    snprintf(line, sizeof(line), "PASS %lu FAIL %lu",
             (unsigned long)g_mbtest_pass, (unsigned long)g_mbtest_fail);
    show_line(32, line);
    show_line(48, step_names[g_mbtest_step < S_COUNT ? g_mbtest_step : 0]);
}

void MbTest_Init(void)
{
    MbStats_Reset();
    MbMaster_Init(&master);
    MbMaster_SetTimeout(&master, 120u);
#if BSP_MODBUS_LOOPBACK
    Mb_Init(&loop_slave);
    loop_req_len = loop_rsp_len = 0u;
    loop_pending = loop_answered = 0u;
#else
    MbPort_Init();
#endif
    g_mbtest_step = 0u;
    g_mbtest_pass = 0u;
    g_mbtest_fail = 0u;
    g_mbtest_skip = 0u;
    g_mbtest_last_result = 0u;
    g_mbtest_fail_mask = 0u;
    g_mbtest_done = 0u;
    g_mbstress_reads = 0u;
    g_mbstress_errors = 0u;
    g_mbstress_torn = 0u;
    g_mbstress_crossings = 0u;
    g_mbstress_done = 0u;
    g_mbstress_last = 0u;
    running = 0u;
    last_result = 0u;
    step_phase = 0u;
#if !BSP_MODBUS_LOOPBACK
    stress_active = 0u;
    stress_have_prev = 0u;
    stress_prev = 0u;
#endif
    next_at = GetTick_ms() + 1000u;  /* let the peer finish booting */
    ui_at = GetTick_ms();
    OLED_Clear(&g_oled);
    ui_refresh(ui_at + 250u, 1);
}

void MbTest_Poll(void)
{
    uint32_t now = GetTick_ms();

    if (g_mbtest_done) {
        ui_refresh(now, 0);
        return;
    }

    if (running) {
        if (MbMaster_Poll(&master, &transport, NULL)) {
#if !BSP_MODBUS_LOOPBACK
            if (stress_active) {
                stress_check();
                running = 0u;
                if (g_mbstress_done) {
                    g_mbtest_done = 1u;
                    ui_refresh(now, 1);
                    return;
                }
                next_at = now + 2u;
                if (now - ui_at >= 5000u)
                    ui_refresh(now, 1);
                return;
            }
#endif
            int outcome = check_step(g_mbtest_step, step_phase);
            last_result = (uint32_t)MbMaster_Result(&master);
            if (outcome == STEP_MORE) {
                running = 1u;
            } else {
                record(outcome);
                ++g_mbtest_step;
                step_phase = 0u;
                running = 0u;
                next_at = now + 5u;
            }
            ui_refresh(now, 1);
        }
        return;
    }

    if (g_mbtest_step >= S_COUNT) {
#if BSP_MODBUS_LOOPBACK
        g_mbtest_done = 1u;
        ui_refresh(now, 1);
        return;
#else
        if (BSP_MB_STRESS_READS == 0u) {
            g_mbtest_done = 1u;
            ui_refresh(now, 1);
            return;
        }
        if (!stress_active) {
            stress_start();
            next_at = now + 5u;
            ui_refresh(now, 1);
            return;
        }
#endif
    }

    if ((int32_t)(now - next_at) < 0)
        return;

#if !BSP_MODBUS_LOOPBACK
    if (stress_active) {
        if (!MbMaster_Read(&master, 1u, MB_FC_READ_HOLDING,
                           MB_HR_COUNTER_HI, 2u)) {
            ++g_mbstress_errors;
            g_mbstress_done = 1u;
            g_mbtest_done = 1u;
            ui_refresh(now, 1);
            return;
        }
        running = 1u;
        if (now - ui_at >= 5000u)
            ui_refresh(now, 1);
        return;
    }
#endif

    step_phase = 0u;
    int started = start_step(g_mbtest_step, 0u);
    if (started == 1) {
        running = 1u;
        ui_refresh(now, 1);
    } else if (started < 0) {
        ++g_mbtest_skip;                 /* reserved for future "not applicable" */
        ++g_mbtest_step;
        next_at = now + 5u;
        ui_refresh(now, 1);
    } else {
        ++g_mbtest_fail;
        ++g_mbtest_step;
        next_at = now + 5u;
        ui_refresh(now, 1);
    }
}

#endif /* BSP_MODBUS_MASTER_TEST && !BSP_MB_SCHED_TEST */
