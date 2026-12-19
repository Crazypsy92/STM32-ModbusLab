#include "modbus_stage6.h"
#include "modbus_port.h"
#include "modbus_rtt.h"
#include "modbus_sched.h"
#include "modbus_wdg.h"
#include "bsp_includes.h"

#ifndef BSP_MB_P6_TEST
#define BSP_MB_P6_TEST 0
#endif
#ifndef BSP_MB_IWDG_ENABLE
#define BSP_MB_IWDG_ENABLE 0
#endif

#if BSP_MB_P6_TEST

/* ------------------------------------------------------------------------- */
/* SWD-visible results                                                        */
/* ------------------------------------------------------------------------- */
volatile uint32_t g_mb6_phase;
volatile uint32_t g_mb6_done;
volatile uint32_t g_mb6_fc08_echo_ok;
volatile uint32_t g_mb6_fc08_std_ok;
volatile uint32_t g_mb6_fc08_mismatch;
volatile uint32_t g_mb6_fc08_inj_crc;
volatile uint32_t g_mb6_fc08_inj_bcast;
volatile uint32_t g_mb6_fc08_inj_exception;
volatile uint32_t g_mb6_fc08_delta_frames;
volatile uint32_t g_mb6_fc08_delta_crc;
volatile uint32_t g_mb6_fc08_delta_exception;
volatile uint32_t g_mb6_fc08_delta_requests;
volatile uint32_t g_mb6_fc08_delta_noresp;
volatile uint32_t g_mb6_fc08_delta_bcast;
volatile uint32_t g_mb6_fc08_std_frames;
volatile uint32_t g_mb6_fc08_std_crc;
volatile uint32_t g_mb6_fc08_std_exception;
volatile uint32_t g_mb6_fc08_std_requests;
volatile uint32_t g_mb6_fc08_std_noresp;
volatile uint32_t g_mb6_e3_req_ok;
volatile uint32_t g_mb6_e3_rollback_ok;
volatile uint32_t g_mb6_e3_rollback_ms;
volatile uint32_t g_mb6_e3_rollback_timeouts;
volatile uint32_t g_mb6_e3_confirm_ok;
volatile uint32_t g_mb6_e3_confirm_polls;
volatile uint32_t g_mb6_e3_restore_ok;
volatile uint32_t g_mb6_e3_factory_ok;
volatile uint32_t g_mb6_cfg_baud;
volatile uint32_t g_mb6_cfg_unit;
volatile uint32_t g_mb6_cfg_state;
volatile uint32_t g_mb6_cfg_rollbacks;
volatile uint32_t g_mb6_cfg_commits;
volatile uint32_t g_mb6_rst_cause;
volatile uint32_t g_mb6_busy_ex_ok;
volatile uint32_t g_mb6_busy_ex_code;
volatile uint32_t g_mb6_unit_rollback_ok;
volatile uint32_t g_mb6_unit_rollback_ms;
volatile uint32_t g_mb6_unit_rollback_timeouts;
volatile uint32_t g_mb6_unit_confirm_ok;
volatile uint32_t g_mb6_unit_confirm_polls;
volatile uint32_t g_mb6_unit_reset_ok;
volatile uint32_t g_mb6_unit_reset_ms;
volatile uint32_t g_mb6_unit_reset_timeouts;
volatile uint32_t g_mb6_unit_after_reset;
volatile uint32_t g_mb6_unit_rst_cause;
volatile uint32_t g_mb6_unit_factory_ok;
volatile uint32_t g_mb6_p19200_req_ok;
volatile uint32_t g_mb6_p19200_commit_ok;
volatile uint32_t g_mb6_p19200_frames;
volatile uint32_t g_mb6_p19200_fail;
volatile uint32_t g_mb6_p19200_timeouts;
volatile uint32_t g_mb6_p19200_crc;
volatile uint32_t g_mb6_p19200_uart_errors;
volatile uint32_t g_mb6_p19200_t15_violations;
volatile uint32_t g_mb6_p19200_brr;
volatile uint32_t g_mb6_p19200_arr;
volatile uint32_t g_mb6_p19200_t15_us;
volatile uint32_t g_mb6_p19200_t35_us;
volatile uint32_t g_mb6_p19200_ok;
volatile uint32_t g_mb6_p19200_restore_ok;
volatile uint32_t g_mb6_p19200_active;
volatile uint32_t g_mb6_iwdg_ok;
volatile uint32_t g_mb6_iwdg_reset_ms;
volatile uint32_t g_mb6_iwdg_timeouts;
volatile uint32_t g_mb6_iwdg_rst_cause;
volatile uint32_t g_mb6_steady_ms;
volatile uint32_t g_mb6_steady_frames;
volatile uint32_t g_mb6_steady_timeouts;
volatile uint32_t g_mb6_steady_crc;
volatile uint32_t g_mb6_steady_uart_errors;
volatile uint32_t g_mb6_fps_x100;
volatile uint32_t g_mb6_rtt_samples;
volatile uint32_t g_mb6_rtt_min_us;
volatile uint32_t g_mb6_rtt_p50_us;
volatile uint32_t g_mb6_rtt_p99_us;
volatile uint32_t g_mb6_rtt_max_us;
volatile uint32_t g_mb6_rtt_overflow;
volatile uint32_t g_mb6_final_snapshot[7];

/* ------------------------------------------------------------------------- */
/* Private state                                                              */
/* ------------------------------------------------------------------------- */
static MbMaster master;
static MbSched sched;

enum {
    P_BOOT = 0,
    P_FC08,
    P_INJECT,
    P_E3_ROLLBACK,
    P_E3_CONFIRM,
    P_IWDG,
    P_E3_RESTORE,
    P_UNIT_ROLLBACK,
    P_UNIT_CONFIRM,
    P_UNIT_IWDG,
    P_FACTORY,
    P_19200,
    P_STEADY,
    P_FINAL,
    P_DONE,
    P_COUNT
};

#define P6_BOOT_MS        3000u
#define P6_TIMEOUT_MS     150u
#define P6_DIRECT_WAIT_MS 800u
#define P6_ROLLBACK_LIMIT 12000u
#define P6_IWDG_LIMIT     10000u
#define P6_STEADY_MS      180000u
#define P6_TRIAL_MS       7000u

static uint32_t phase_start;
static uint32_t steady_start_ms;
static uint32_t steady_start_polls;
static uint32_t steady_start_timeouts;
static uint32_t steady_start_crc;
static uint32_t steady_start_uart;

/* ------------------------------------------------------------------------- */
/* Transport                                                                  */
/* ------------------------------------------------------------------------- */
static int uart_send(void *ctx, const uint8_t *adu, size_t len) {
    (void)ctx;
    MbPort_FlushRx();
    return MbPort_SendAsync(adu, len) ? 0 : -1;
}

static int uart_tx_busy(void *ctx) {
    (void)ctx;
    return MbPort_TxBusy();
}

static size_t uart_recv(void *ctx, uint8_t *buf, size_t cap) {
    (void)ctx;
    if (cap < MB_RTU_MAX_ADU)
        return 0u;
    return MbPort_Receive(buf);
}

static uint32_t uart_now(void *ctx) {
    (void)ctx;
    return GetTick_ms();
}

static uint32_t uart_now_us(void *ctx) {
    (void)ctx;
    return MbPort_NowUs();
}

static const MbTransport transport = {uart_send, uart_tx_busy, uart_recv, uart_now, uart_now_us};

/* ------------------------------------------------------------------------- */
/* Helpers                                                                    */
/* ------------------------------------------------------------------------- */
static uint16_t be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static void delay_feed(uint32_t ms) {
    uint32_t start = GetTick_ms();
    while ((uint32_t)(GetTick_ms() - start) < ms) {
        MbWdg_Feed();
        Delay_ms(5u);
    }
}

static int wait_done(uint32_t limit_ms) {
    uint32_t start = GetTick_ms();
    while (MbMaster_Busy(&master)) {
        (void)MbMaster_Poll(&master, &transport, NULL);
        MbWdg_Feed();
        if ((uint32_t)(GetTick_ms() - start) > limit_ms)
            return MB_MRES_BUSY;
    }
    return MbMaster_Result(&master);
}

static int direct_write(uint8_t unit, uint16_t addr, uint16_t value) {
    if (!MbMaster_WriteRegister(&master, unit, addr, value))
        return MB_MRES_PARAM;
    return wait_done(P6_DIRECT_WAIT_MS);
}

static int direct_read(uint8_t unit, uint16_t addr, uint16_t qty, uint16_t *out) {
    if (!MbMaster_Read(&master, unit, MB_FC_READ_HOLDING, addr, qty))
        return MB_MRES_PARAM;
    int r = wait_done(P6_DIRECT_WAIT_MS);
    if (r == MB_MRES_OK && out != NULL) {
        uint16_t len = MbMaster_DataLen(&master);
        const uint8_t *d = MbMaster_Data(&master);
        for (uint16_t i = 0u; i < qty && (uint16_t)(2u * i + 1u) < len; ++i)
            out[i] = be16(d + 2u * i);
    }
    return r;
}

static int set_master_baud(uint32_t baud) {
    if (MbPort_GetBaud() == baud)
        return 1;
    for (unsigned i = 0u; i < 100u; ++i) {
        MbPort_FlushRx();
        if (MbPort_SetBaud(baud))
            return 1;
        delay_feed(5u);
    }
    return 0;
}

static int fc08_counter(uint16_t sub, uint16_t *value) {
    if (!MbMaster_Diagnostics(&master, 1u, sub, NULL, 0u))
        return 0;
    if (wait_done(P6_DIRECT_WAIT_MS) != MB_MRES_OK)
        return 0;
    if (MbMaster_PduLen(&master) != 4u)
        return 0;
    const uint8_t *d = MbMaster_Pdu(&master);
    if (be16(d) != sub)
        return 0;
    *value = be16(d + 2u);
    return 1;
}

static int fc08_echo(void) {
    static const uint8_t echo[4] = {0x12u, 0x34u, 0x56u, 0x78u};
    if (!MbMaster_Diagnostics(&master, 1u, MB_DIAG_RETURN_QUERY, echo, sizeof(echo)))
        return 0;
    if (wait_done(P6_DIRECT_WAIT_MS) != MB_MRES_OK)
        return 0;
    if (MbMaster_PduLen(&master) != 6u)
        return 0;
    const uint8_t *d = MbMaster_Pdu(&master);
    return be16(d) == MB_DIAG_RETURN_QUERY && memcmp(d + 2u, echo, sizeof(echo)) == 0;
}

static int fc08_snapshot(uint32_t out[7]) {
    if (!MbMaster_Diagnostics(&master, 1u, MB_DIAG_LAB_SNAPSHOT, NULL, 0u))
        return 0;
    if (wait_done(P6_DIRECT_WAIT_MS) != MB_MRES_OK)
        return 0;
    if (MbMaster_PduLen(&master) != (uint16_t)(2u + 4u * MB_DIAG_LAB_WORDS))
        return 0;
    const uint8_t *d = MbMaster_Pdu(&master);
    if (be16(d) != MB_DIAG_LAB_SNAPSHOT)
        return 0;
    for (unsigned i = 0u; i < MB_DIAG_LAB_WORDS; ++i)
        out[i] = be32(d + 2u + 4u * i);
    return 1;
}

static void read_cfg_status(uint8_t unit) {
    uint16_t regs[8];
    if (direct_read(unit, MB_HR_CFG_BAUD, 8u, regs) != MB_MRES_OK)
        return;
    g_mb6_cfg_baud = MB_HR_BAUD_FROM_CODE(regs[0]);
    g_mb6_cfg_unit = regs[1];
    g_mb6_cfg_state = regs[4];
    g_mb6_cfg_rollbacks = regs[5];
    g_mb6_cfg_commits = regs[6];
    g_mb6_rst_cause = regs[7];
}

static void run_fc08_phase(void) {
    g_mb6_fc08_echo_ok = fc08_echo() ? 1u : 0u;

    uint32_t snap0[7];
    if (!fc08_snapshot(snap0)) {
        g_mb6_fc08_mismatch = 0xFFFFFFFFu;
        return;
    }

    /* Known injections: 5 bad-CRC frames, 3 broadcast writes, 2 exceptions. */
    for (unsigned i = 0u; i < 5u; ++i) {
        uint8_t raw[8];
        raw[0] = 1u;
        raw[1] = MB_FC_READ_HOLDING;
        raw[2] = 0u;
        raw[3] = 0u;
        raw[4] = 0u;
        raw[5] = 1u;
        size_t len = Mb_AduFinish(raw, 6u);
        if (len == 0u)
            continue;
        raw[len - 1u] ^= 0x01u;
        if (MbMaster_StartRaw(&master, raw, len, 0)) {
            (void)wait_done(P6_DIRECT_WAIT_MS);
            g_mb6_fc08_inj_crc++;
        }
        delay_feed(15u); /* let the slave close/consume the frame */
    }
    for (unsigned i = 0u; i < 3u; ++i) {
        if (direct_write(0u, MB_HR_PERIOD, 42u) == MB_MRES_OK)
            g_mb6_fc08_inj_bcast++;
        delay_feed(15u);
    }
    for (unsigned i = 0u; i < 2u; ++i) {
        if (direct_write(1u, MB_HR_COUNTER_HI, 0x1234u) == MB_MRES_EXCEPTION)
            g_mb6_fc08_inj_exception++;
        delay_feed(15u);
    }

    uint32_t snap1[7];
    if (!fc08_snapshot(snap1)) {
        g_mb6_fc08_mismatch = 0xFFFFFFFFu;
        return;
    }

    g_mb6_fc08_delta_frames = snap1[0] - snap0[0];
    g_mb6_fc08_delta_crc = snap1[1] - snap0[1];
    g_mb6_fc08_delta_exception = snap1[2] - snap0[2];
    g_mb6_fc08_delta_requests = snap1[3] - snap0[3];
    g_mb6_fc08_delta_noresp = snap1[4] - snap0[4];
    g_mb6_fc08_delta_bcast = snap1[6] - snap0[6];

    /* snap0 -> snap1 includes the injections plus the snap1 request itself. */
    uint32_t mismatch = 0u;
    if (g_mb6_fc08_delta_frames !=
        g_mb6_fc08_inj_crc + g_mb6_fc08_inj_bcast + g_mb6_fc08_inj_exception + 1u)
        mismatch++;
    if (g_mb6_fc08_delta_crc != g_mb6_fc08_inj_crc)
        mismatch++;
    if (g_mb6_fc08_delta_exception != g_mb6_fc08_inj_exception)
        mismatch++;
    if (g_mb6_fc08_delta_requests != g_mb6_fc08_inj_bcast + g_mb6_fc08_inj_exception + 1u)
        mismatch++;
    if (g_mb6_fc08_delta_noresp != g_mb6_fc08_inj_bcast)
        mismatch++;
    if (g_mb6_fc08_delta_bcast != g_mb6_fc08_inj_bcast)
        mismatch++;

    /* Standard 16-bit sub-functions, read after snap1. Each counter read adds
     * one frame and one request, so account for the exact sequence. */
    uint16_t v_frames = 0u, v_crc = 0u, v_ex = 0u, v_req = 0u, v_noresp = 0u;
    int ok = 1;
    ok &= fc08_counter(MB_DIAG_BUS_MESSAGE_COUNT, &v_frames);
    ok &= fc08_counter(MB_DIAG_BUS_COMM_ERROR_COUNT, &v_crc);
    ok &= fc08_counter(MB_DIAG_BUS_EXCEPTION_COUNT, &v_ex);
    ok &= fc08_counter(MB_DIAG_SERVER_MESSAGE_COUNT, &v_req);
    ok &= fc08_counter(MB_DIAG_SERVER_NO_RESPONSE, &v_noresp);
    g_mb6_fc08_std_frames = v_frames;
    g_mb6_fc08_std_crc = v_crc;
    g_mb6_fc08_std_exception = v_ex;
    g_mb6_fc08_std_requests = v_req;
    g_mb6_fc08_std_noresp = v_noresp;
    if (ok && (uint32_t)v_frames == (snap1[0] & 0xFFFFu) + 1u &&
        (uint32_t)v_crc == (snap1[1] & 0xFFFFu) && (uint32_t)v_ex == (snap1[2] & 0xFFFFu) &&
        (uint32_t)v_req == (snap1[3] & 0xFFFFu) + 4u && (uint32_t)v_noresp == (snap1[4] & 0xFFFFu))
        g_mb6_fc08_std_ok = 1u;
    else
        mismatch++;

    g_mb6_fc08_mismatch = mismatch;
}

static void run_e3_rollback(void) {
    if (direct_write(1u, MB_HR_CFG_BAUD, MB_HR_BAUD_CODE(9600u)) == MB_MRES_OK)
        g_mb6_e3_req_ok = 1u;

    uint32_t start = GetTick_ms();
    uint32_t timeouts = 0u;
    g_mb6_e3_rollback_ok = 0u;
    g_mb6_e3_rollback_ms = 0xFFFFFFFFu;
    while ((uint32_t)(GetTick_ms() - start) < P6_ROLLBACK_LIMIT) {
        if (direct_read(1u, MB_HR_ENABLE, 1u, NULL) == MB_MRES_OK) {
            g_mb6_e3_rollback_ok = 1u;
            g_mb6_e3_rollback_ms = GetTick_ms() - start;
            break;
        }
        timeouts++;
        delay_feed(20u);
    }
    g_mb6_e3_rollback_timeouts = timeouts;
    read_cfg_status(1u);
    if (g_mb6_e3_rollback_ok && g_mb6_cfg_baud == 115200u && g_mb6_cfg_rollbacks >= 1u)
        ;
    else
        g_mb6_e3_rollback_ok = 0u;
}

static void run_e3_confirm(void) {
    g_mb6_e3_confirm_ok = 0u;
    g_mb6_e3_confirm_polls = 0u;
    if (direct_write(1u, MB_HR_CFG_BAUD, MB_HR_BAUD_CODE(9600u)) != MB_MRES_OK)
        return;
    delay_feed(250u);
    if (!set_master_baud(9600u))
        return;
    if (direct_write(1u, MB_HR_CFG_COMMIT, MB_HR_CFG_COMMIT_MAGIC) != MB_MRES_OK)
        return;
    delay_feed(300u);
    for (unsigned i = 0u; i < 10u; ++i) {
        if (direct_read(1u, MB_HR_ENABLE, 1u, NULL) == MB_MRES_OK)
            g_mb6_e3_confirm_polls++;
        delay_feed(30u);
    }
    read_cfg_status(1u);
    if (g_mb6_e3_confirm_polls >= 8u && g_mb6_cfg_state == MB_CFG_STATE_COMMITTED &&
        g_mb6_cfg_baud == 9600u)
        g_mb6_e3_confirm_ok = 1u;
}

static void run_iwdg(void) {
    g_mb6_iwdg_ok = 0u;
    g_mb6_iwdg_reset_ms = 0xFFFFFFFFu;
    g_mb6_iwdg_timeouts = 0u;
    if (direct_write(1u, MB_HR_CMD, MB_HR_CMD_HANG) != MB_MRES_OK)
        return;

    uint32_t start = GetTick_ms();
    while ((uint32_t)(GetTick_ms() - start) < P6_IWDG_LIMIT) {
        if (direct_read(1u, MB_HR_ENABLE, 1u, NULL) == MB_MRES_OK) {
            g_mb6_iwdg_ok = 1u;
            g_mb6_iwdg_reset_ms = GetTick_ms() - start;
            break;
        }
        g_mb6_iwdg_timeouts++;
        delay_feed(20u);
    }
    read_cfg_status(1u);
    g_mb6_iwdg_rst_cause = g_mb6_rst_cause;
    if (g_mb6_iwdg_ok && (g_mb6_rst_cause & MB_RST_IWDG) != 0u && g_mb6_cfg_baud == 9600u)
        ;
    else
        g_mb6_iwdg_ok = 0u;
}

static void run_e3_restore(void) {
    g_mb6_e3_restore_ok = 0u;
    if (direct_write(1u, MB_HR_CFG_BAUD, MB_HR_BAUD_CODE(115200u)) != MB_MRES_OK)
        return;
    delay_feed(250u);
    if (!set_master_baud(115200u))
        return;
    if (direct_write(1u, MB_HR_CFG_COMMIT, MB_HR_CFG_COMMIT_MAGIC) != MB_MRES_OK)
        return;
    delay_feed(300u);
    unsigned ok = 0u;
    for (unsigned i = 0u; i < 10u; ++i) {
        if (direct_read(1u, MB_HR_ENABLE, 1u, NULL) == MB_MRES_OK)
            ok++;
        delay_feed(30u);
    }
    read_cfg_status(1u);
    if (ok >= 8u && g_mb6_cfg_baud == 115200u)
        g_mb6_e3_restore_ok = 1u;
}

static void run_factory_from(uint8_t from_unit) {
    g_mb6_e3_factory_ok = 0u;
    if (direct_write(from_unit, MB_HR_CFG_FACTORY, MB_HR_CFG_FACTORY_MAGIC) != MB_MRES_OK)
        return;
    delay_feed(300u);
    if (direct_write(1u, MB_HR_CFG_COMMIT, MB_HR_CFG_COMMIT_MAGIC) != MB_MRES_OK)
        return;
    delay_feed(300u);
    read_cfg_status(1u);
    if (g_mb6_cfg_baud == 115200u && g_mb6_cfg_unit == 1u &&
        g_mb6_cfg_state == MB_CFG_STATE_COMMITTED)
        g_mb6_e3_factory_ok = 1u;
}

/* MB-E4a: unit 1 -> 2 without confirm must roll back to unit 1.
 * While the trial window is open, a second change request addressed to the
 * new unit id must be answered with exception 06, not an FC06 echo. */
static void run_unit_rollback(void) {
    g_mb6_unit_rollback_ok = 0u;
    g_mb6_unit_rollback_ms = 0xFFFFFFFFu;
    g_mb6_unit_rollback_timeouts = 0u;
    g_mb6_busy_ex_ok = 0u;
    g_mb6_busy_ex_code = 0u;

    if (direct_write(1u, MB_HR_CFG_UNIT, 2u) != MB_MRES_OK)
        return;
    delay_feed(300u); /* reply TX done, new unit applied */

    int r = direct_write(2u, MB_HR_CFG_UNIT, 3u);
    g_mb6_busy_ex_code = (r == MB_MRES_EXCEPTION) ? (uint32_t)MbMaster_ExceptionCode(&master)
                                                  : (0x100u | (uint32_t)r);
    if (r == MB_MRES_EXCEPTION && MbMaster_ExceptionCode(&master) == MB_EX_SLAVE_BUSY)
        g_mb6_busy_ex_ok = 1u;

    uint32_t start = GetTick_ms();
    uint32_t timeouts = 0u;
    while ((uint32_t)(GetTick_ms() - start) < P6_ROLLBACK_LIMIT) {
        if (direct_read(1u, MB_HR_ENABLE, 1u, NULL) == MB_MRES_OK) {
            g_mb6_unit_rollback_ok = 1u;
            g_mb6_unit_rollback_ms = GetTick_ms() - start;
            break;
        }
        timeouts++;
        delay_feed(20u);
    }
    g_mb6_unit_rollback_timeouts = timeouts;
    read_cfg_status(1u);
    if (g_mb6_unit_rollback_ok && g_mb6_cfg_unit == 1u && g_mb6_cfg_rollbacks >= 1u)
        ;
    else
        g_mb6_unit_rollback_ok = 0u;
}

/* MB-E4b: unit 1 -> 2, confirm at unit 2, then the new id must survive a
 * real IWDG reset and keep answering as unit 2. */
static void run_unit_confirm(void) {
    g_mb6_unit_confirm_ok = 0u;
    g_mb6_unit_confirm_polls = 0u;
    if (direct_write(1u, MB_HR_CFG_UNIT, 2u) != MB_MRES_OK)
        return;
    delay_feed(300u);
    if (direct_write(2u, MB_HR_CFG_COMMIT, MB_HR_CFG_COMMIT_MAGIC) != MB_MRES_OK)
        return;
    delay_feed(300u);
    for (unsigned i = 0u; i < 10u; ++i) {
        if (direct_read(2u, MB_HR_ENABLE, 1u, NULL) == MB_MRES_OK)
            g_mb6_unit_confirm_polls++;
        delay_feed(30u);
    }
    read_cfg_status(2u);
    if (g_mb6_unit_confirm_polls >= 8u && g_mb6_cfg_state == MB_CFG_STATE_COMMITTED &&
        g_mb6_cfg_unit == 2u)
        g_mb6_unit_confirm_ok = 1u;
}

static void run_unit_iwdg(void) {
    g_mb6_unit_reset_ok = 0u;
    g_mb6_unit_reset_ms = 0xFFFFFFFFu;
    g_mb6_unit_reset_timeouts = 0u;
    g_mb6_unit_after_reset = 0u;
    g_mb6_unit_rst_cause = 0u;
    if (direct_write(2u, MB_HR_CMD, MB_HR_CMD_HANG) != MB_MRES_OK)
        return;

    uint32_t start = GetTick_ms();
    while ((uint32_t)(GetTick_ms() - start) < P6_IWDG_LIMIT) {
        if (direct_read(2u, MB_HR_ENABLE, 1u, NULL) == MB_MRES_OK) {
            g_mb6_unit_reset_ok = 1u;
            g_mb6_unit_reset_ms = GetTick_ms() - start;
            break;
        }
        g_mb6_unit_reset_timeouts++;
        delay_feed(20u);
    }
    read_cfg_status(2u);
    g_mb6_unit_after_reset = g_mb6_cfg_unit;
    g_mb6_unit_rst_cause = g_mb6_rst_cause;
    if (g_mb6_unit_reset_ok && (g_mb6_rst_cause & MB_RST_IWDG) != 0u && g_mb6_cfg_unit == 2u)
        ;
    else
        g_mb6_unit_reset_ok = 0u;
}

/* MB-E4c: 19200 8E1 is the exact 1.5/3.5-character boundary. Commit at
 * 19200, run 1200 mixed read/write transactions, then restore 115200. */
static void run_19200(void) {
    g_mb6_p19200_req_ok = 0u;
    g_mb6_p19200_commit_ok = 0u;
    g_mb6_p19200_frames = 0u;
    g_mb6_p19200_fail = 0u;
    g_mb6_p19200_timeouts = 0u;
    g_mb6_p19200_crc = 0u;
    g_mb6_p19200_uart_errors = 0u;
    g_mb6_p19200_t15_violations = 0u;
    g_mb6_p19200_brr = 0u;
    g_mb6_p19200_arr = 0u;
    g_mb6_p19200_t15_us = 0u;
    g_mb6_p19200_t35_us = 0u;
    g_mb6_p19200_ok = 0u;
    g_mb6_p19200_restore_ok = 0u;
    g_mb6_p19200_active = 0u;

    if (direct_write(1u, MB_HR_CFG_BAUD, MB_HR_BAUD_CODE(19200u)) != MB_MRES_OK)
        return;
    g_mb6_p19200_req_ok = 1u;
    delay_feed(300u);
    if (!set_master_baud(19200u))
        return;
    if (direct_write(1u, MB_HR_CFG_COMMIT, MB_HR_CFG_COMMIT_MAGIC) != MB_MRES_OK)
        return;
    g_mb6_p19200_commit_ok = 1u;
    delay_feed(300u);

    uint32_t t15 = 0u, t35 = 0u;
    g_mb6_p19200_brr = USART2->BRR;
    g_mb6_p19200_arr = TIM3->ARR;
    MbPort_GetTiming(&t15, &t35);
    g_mb6_p19200_t15_us = t15;
    g_mb6_p19200_t35_us = t35;

    uint32_t timeouts0 = g_mb_stats.master_timeouts;
    uint32_t crc0 = g_mb_stats.master_crc_errors;
    uint32_t uart0 = g_mb_stats.uart_errors;
    uint32_t t15v0 = g_mb_stats.t15_violations;

    g_mb6_p19200_active = 1u;
    for (unsigned i = 0u; i < 1200u; ++i) {
        int r;
        if ((i & 1u) == 0u)
            r = direct_read(1u, MB_HR_ENABLE, 1u, NULL);
        else
            r = direct_write(1u, MB_HR_SCRATCH_HI, (uint16_t)(0x5A00u + (i & 0xFFu)));
        if (r == MB_MRES_OK)
            g_mb6_p19200_frames++;
        else
            g_mb6_p19200_fail++;
        delay_feed(2u);
    }
    g_mb6_p19200_timeouts = g_mb_stats.master_timeouts - timeouts0;
    g_mb6_p19200_crc = g_mb_stats.master_crc_errors - crc0;
    g_mb6_p19200_uart_errors = g_mb_stats.uart_errors - uart0;
    g_mb6_p19200_t15_violations = g_mb_stats.t15_violations - t15v0;
    g_mb6_p19200_active = 0u;

    if (g_mb6_p19200_frames >= 1000u && g_mb6_p19200_fail == 0u && g_mb6_p19200_timeouts == 0u &&
        g_mb6_p19200_crc == 0u && g_mb6_p19200_uart_errors == 0u &&
        g_mb6_p19200_t15_violations == 0u)
        g_mb6_p19200_ok = 1u;

    if (direct_write(1u, MB_HR_CFG_BAUD, MB_HR_BAUD_CODE(115200u)) != MB_MRES_OK)
        return;
    delay_feed(300u);
    if (!set_master_baud(115200u))
        return;
    if (direct_write(1u, MB_HR_CFG_COMMIT, MB_HR_CFG_COMMIT_MAGIC) != MB_MRES_OK)
        return;
    delay_feed(300u);
    unsigned ok = 0u;
    for (unsigned i = 0u; i < 10u; ++i) {
        if (direct_read(1u, MB_HR_ENABLE, 1u, NULL) == MB_MRES_OK)
            ok++;
        delay_feed(30u);
    }
    read_cfg_status(1u);
    if (g_mb6_p19200_ok && ok >= 8u && g_mb6_cfg_baud == 115200u && g_mb6_cfg_unit == 1u)
        g_mb6_p19200_restore_ok = 1u;
}

static void steady_begin(uint32_t now) {
    MbRtt_Reset(&g_mb_rtt);
    g_mb_stats.rtt_samples = 0u;
    g_mb_stats.rtt_min_us = 0u;
    g_mb_stats.rtt_max_us = 0u;
    g_mb_stats.rtt_p50_us = 0u;
    g_mb_stats.rtt_p99_us = 0u;
    g_mb_stats.rtt_hist_overflow = 0u;

    MbSched_SetEnabled(&sched, 1);
    MbSched_SetPollPeriod(&sched, 1u);
    MbSched_SetFrameGap(&sched, 2u);
    MbSched_SetBackoffEnabled(&sched, 1);
    MbSched_ForceNodeOnline(&sched, 1u, now);
    steady_start_ms = now;
    steady_start_polls = g_mb_stats.sched_polls_ok;
    steady_start_timeouts = g_mb_stats.master_timeouts;
    steady_start_crc = g_mb_stats.master_crc_errors;
    steady_start_uart = g_mb_stats.uart_errors;
}

static void steady_finish(uint32_t now) {
    uint32_t elapsed = now - steady_start_ms;
    uint32_t frames = g_mb_stats.sched_polls_ok - steady_start_polls;
    g_mb6_steady_ms = elapsed;
    g_mb6_steady_frames = frames;
    g_mb6_steady_timeouts = g_mb_stats.master_timeouts - steady_start_timeouts;
    g_mb6_steady_crc = g_mb_stats.master_crc_errors - steady_start_crc;
    g_mb6_steady_uart_errors = g_mb_stats.uart_errors - steady_start_uart;
    g_mb6_fps_x100 = elapsed != 0u ? (frames * 100000u) / elapsed : 0u;

    g_mb6_rtt_samples = g_mb_rtt.samples;
    g_mb6_rtt_min_us = g_mb_rtt.min_us;
    g_mb6_rtt_p50_us = g_mb_rtt.p50_us;
    g_mb6_rtt_p99_us = g_mb_rtt.p99_us;
    g_mb6_rtt_max_us = g_mb_rtt.max_us;
    g_mb6_rtt_overflow = g_mb_rtt.overflow;
}

/* ------------------------------------------------------------------------- */
/* Public entry points                                                        */
/* ------------------------------------------------------------------------- */
void Mb6_Init(void) {
    MbStats_Reset();
    MbMaster_Init(&master);
    MbMaster_SetTimeout(&master, P6_TIMEOUT_MS);
    MbPort_Init();

    MbSched_Init(&sched, &master, &transport, NULL, GetTick_ms());
    MbSched_SetPollPeriod(&sched, 20u);
    MbSched_SetFrameGap(&sched, 5u);
    MbSched_SetBackoffEnabled(&sched, 1);
    (void)MbSched_AddNode(&sched, 1u, GetTick_ms());
    (void)MbSched_AddPoll(&sched, 1u, MB_FC_READ_HOLDING, 0u, 2u, GetTick_ms());

    g_mb6_phase = P_BOOT;
    g_mb6_done = 0u;
    g_mb6_fc08_echo_ok = 0u;
    g_mb6_fc08_std_ok = 0u;
    g_mb6_fc08_mismatch = 0u;
    g_mb6_fc08_inj_crc = 0u;
    g_mb6_fc08_inj_bcast = 0u;
    g_mb6_fc08_inj_exception = 0u;
    g_mb6_e3_req_ok = 0u;
    g_mb6_e3_rollback_ok = 0u;
    g_mb6_e3_rollback_ms = 0xFFFFFFFFu;
    g_mb6_e3_rollback_timeouts = 0u;
    g_mb6_e3_confirm_ok = 0u;
    g_mb6_e3_confirm_polls = 0u;
    g_mb6_e3_restore_ok = 0u;
    g_mb6_e3_factory_ok = 0u;
    g_mb6_cfg_baud = 0u;
    g_mb6_cfg_unit = 0u;
    g_mb6_cfg_state = 0u;
    g_mb6_cfg_rollbacks = 0u;
    g_mb6_cfg_commits = 0u;
    g_mb6_rst_cause = 0u;
    g_mb6_busy_ex_ok = 0u;
    g_mb6_busy_ex_code = 0u;
    g_mb6_unit_rollback_ok = 0u;
    g_mb6_unit_rollback_ms = 0xFFFFFFFFu;
    g_mb6_unit_rollback_timeouts = 0u;
    g_mb6_unit_confirm_ok = 0u;
    g_mb6_unit_confirm_polls = 0u;
    g_mb6_unit_reset_ok = 0u;
    g_mb6_unit_reset_ms = 0xFFFFFFFFu;
    g_mb6_unit_reset_timeouts = 0u;
    g_mb6_unit_after_reset = 0u;
    g_mb6_unit_rst_cause = 0u;
    g_mb6_unit_factory_ok = 0u;
    g_mb6_p19200_req_ok = 0u;
    g_mb6_p19200_commit_ok = 0u;
    g_mb6_p19200_frames = 0u;
    g_mb6_p19200_fail = 0u;
    g_mb6_p19200_timeouts = 0u;
    g_mb6_p19200_crc = 0u;
    g_mb6_p19200_uart_errors = 0u;
    g_mb6_p19200_t15_violations = 0u;
    g_mb6_p19200_brr = 0u;
    g_mb6_p19200_arr = 0u;
    g_mb6_p19200_t15_us = 0u;
    g_mb6_p19200_t35_us = 0u;
    g_mb6_p19200_ok = 0u;
    g_mb6_p19200_restore_ok = 0u;
    g_mb6_p19200_active = 0u;
    g_mb6_iwdg_ok = 0u;
    g_mb6_iwdg_reset_ms = 0xFFFFFFFFu;
    g_mb6_iwdg_timeouts = 0u;
    g_mb6_iwdg_rst_cause = 0u;
    g_mb6_steady_ms = 0u;
    g_mb6_steady_frames = 0u;
    g_mb6_steady_timeouts = 0u;
    g_mb6_steady_crc = 0u;
    g_mb6_steady_uart_errors = 0u;
    g_mb6_fps_x100 = 0u;
    g_mb6_rtt_samples = 0u;
    g_mb6_rtt_min_us = 0u;
    g_mb6_rtt_p50_us = 0u;
    g_mb6_rtt_p99_us = 0u;
    g_mb6_rtt_max_us = 0u;
    g_mb6_rtt_overflow = 0u;
    for (unsigned i = 0u; i < 7u; ++i)
        g_mb6_final_snapshot[i] = 0u;

    phase_start = GetTick_ms();

    OLED_Clear(&g_oled);
    OLED_ShowString(&g_oled, 0, 0, "MB6 P6 V1.0", OLED_8X16);
    OLED_ShowString(&g_oled, 0, 16, "RUNNING...", OLED_8X16);
    OLED_Update(&g_oled);
}

void Mb6_Poll(void) {
    uint32_t now = GetTick_ms();
    if (g_mb6_done)
        return;
    MbWdg_Feed();

    switch (g_mb6_phase) {
        case P_BOOT:
            (void)MbSched_Poll(&sched, now);
            if ((uint32_t)(now - phase_start) >= P6_BOOT_MS) {
                /* Stop scheduling new polls, then let the in-flight one finish. */
                MbSched_SetEnabled(&sched, 0);
                uint32_t guard = GetTick_ms();
                while (MbSched_Busy(&sched) && (uint32_t)(GetTick_ms() - guard) < 1000u) {
                    (void)MbSched_Poll(&sched, GetTick_ms());
                    MbWdg_Feed();
                }
                g_mb6_phase = P_FC08;
                phase_start = GetTick_ms();
            }
            break;
        case P_FC08:
            run_fc08_phase();
            g_mb6_phase = P_INJECT;
            phase_start = GetTick_ms();
            break;
        case P_INJECT:
            /* run_fc08_phase already injected; this phase exists so the SWD
             * snapshot catches a stable state without changing counters. */
            g_mb6_phase = P_E3_ROLLBACK;
            phase_start = GetTick_ms();
            break;
        case P_E3_ROLLBACK:
            run_e3_rollback();
            g_mb6_phase = P_E3_CONFIRM;
            phase_start = GetTick_ms();
            break;
        case P_E3_CONFIRM:
            run_e3_confirm();
            g_mb6_phase = P_IWDG;
            phase_start = GetTick_ms();
            break;
        case P_IWDG:
            run_iwdg();
            g_mb6_phase = P_E3_RESTORE;
            phase_start = GetTick_ms();
            break;
        case P_E3_RESTORE:
            run_e3_restore();
            g_mb6_phase = P_UNIT_ROLLBACK;
            phase_start = GetTick_ms();
            break;
        case P_UNIT_ROLLBACK:
            run_unit_rollback();
            g_mb6_phase = P_UNIT_CONFIRM;
            phase_start = GetTick_ms();
            break;
        case P_UNIT_CONFIRM:
            run_unit_confirm();
            g_mb6_phase = P_UNIT_IWDG;
            phase_start = GetTick_ms();
            break;
        case P_UNIT_IWDG:
            run_unit_iwdg();
            g_mb6_phase = P_FACTORY;
            phase_start = GetTick_ms();
            break;
        case P_FACTORY:
            run_factory_from(2u);
            g_mb6_unit_factory_ok = g_mb6_e3_factory_ok;
            g_mb6_phase = P_19200;
            phase_start = GetTick_ms();
            break;
        case P_19200:
            run_19200();
            g_mb6_phase = P_STEADY;
            phase_start = GetTick_ms();
            steady_begin(GetTick_ms());
            break;
        case P_STEADY:
            (void)MbSched_Poll(&sched, now);
            if ((uint32_t)(now - steady_start_ms) >= P6_STEADY_MS) {
                MbSched_SetEnabled(&sched, 0);
                uint32_t guard = GetTick_ms();
                while (MbSched_Busy(&sched) && (uint32_t)(GetTick_ms() - guard) < 1000u) {
                    (void)MbSched_Poll(&sched, GetTick_ms());
                    MbWdg_Feed();
                }
                steady_finish(GetTick_ms());
                g_mb6_phase = P_FINAL;
                phase_start = GetTick_ms();
            }
            break;
        case P_FINAL:
            if ((uint32_t)(now - phase_start) >= 500u) {
                uint32_t snap[7];
                if (fc08_snapshot(snap)) {
                    for (unsigned i = 0u; i < 7u; ++i)
                        g_mb6_final_snapshot[i] = snap[i];
                }
                g_mb6_done = 1u;
                g_mb6_phase = P_DONE;
            }
            break;
        case P_DONE:
        default:
            break;
    }
}

#endif /* BSP_MB_P6_TEST */
