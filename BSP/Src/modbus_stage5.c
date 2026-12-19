#include "modbus_stage5.h"
#include "modbus_router.h"
#include "modbus_sched.h"
#include "modbus_port.h"
#include "bsp_includes.h"

#ifndef BSP_MB_SCHED_TEST
#define BSP_MB_SCHED_TEST 0
#endif

#if BSP_MB_SCHED_TEST

/* ------------------------------------------------------------------------- */
/* SWD-visible results                                                        */
/* ------------------------------------------------------------------------- */
volatile uint32_t g_mb5_phase;
volatile uint32_t g_mb5_done;
volatile uint32_t g_mb5_cfg_bursts;
volatile uint32_t g_mb5_cmd_posts;
volatile uint32_t g_mb5_bcast_posts;
volatile uint32_t g_mb5_base_ok[5];
volatile uint32_t g_mb5_noback_ok[5];
volatile uint32_t g_mb5_back_ok[5];
volatile uint32_t g_mb5_base_ok01;
volatile uint32_t g_mb5_noback_ok01;
volatile uint32_t g_mb5_back_ok01;
volatile uint32_t g_mb5_noback_ratio_permille;
volatile uint32_t g_mb5_back_ratio_permille;
volatile uint32_t g_mb5_recover_ms;
volatile uint32_t g_mb5_recover_ok;
volatile uint32_t g_mb5_write_posts;
volatile uint32_t g_mb5_write_ok;
volatile uint32_t g_mb5_write_bypass;
volatile uint32_t g_mb5_write_lat_last_ms;
volatile uint32_t g_mb5_write_lat_max_ms;
volatile uint32_t g_mb5_write_lat_total_ms;
volatile uint32_t g_mb5_crc_rejects;
volatile uint32_t g_mb5_unit_rejects;
volatile uint32_t g_mb5_crc_node1_ok;
volatile uint32_t g_mb5_unit_node1_ok;
volatile uint32_t g_mb5_busy_node1_ok;
volatile uint32_t g_mb5_node_ok[5];
volatile uint32_t g_mb5_node_fail[5];
volatile uint32_t g_mb5_offline_events;
volatile uint32_t g_mb5_restores;
volatile uint32_t g_mb5_probe_attempts;
volatile uint32_t g_mb5_probe_ok;
volatile uint32_t g_mb5_polls_ok;
volatile uint32_t g_mb5_polls_fail;
volatile uint32_t g_mb5_writes_ok;
volatile uint32_t g_mb5_writes_fail;
volatile uint32_t g_mb5_bad_crc_total;
volatile uint32_t g_mb5_bad_unit_total;
volatile uint32_t g_mb5_queue_left;

/* ------------------------------------------------------------------------- */
/* Private state                                                              */
/* ------------------------------------------------------------------------- */
static MbMaster master;
static MbSched sched;

enum {
    P_BOOT = 0,
    P_BASE,
    P_NOBACK,
    P_BACK,
    P_RECOVER,
    P_WRITE,
    P_CRC,
    P_UNIT,
    P_BUSY,
    P_FINAL,
    P_DONE,
    P_COUNT
};

#define MB5_BASE_MS    10000u
#define MB5_NOBACK_MS  10000u
#define MB5_BACK_MS    10000u
#define MB5_SETTLE_MS  1000u
#define MB5_RECOVER_MS 6000u
#define MB5_WRITE_MS   5000u
#define MB5_E2_MS      4000u
#define MB5_FINAL_MS   2000u
#define MB5_TIMEOUT_MS 150u
#define MB5_POLL_MS    20u

static uint32_t phase_start;
static uint32_t phase_end;
static uint32_t wstart[5];
static uint8_t window_started;
static uint32_t settle_end;
static uint32_t recover_start;
static uint32_t recover_ok3;
static uint32_t write_next;
static uint32_t write_seq;
static uint32_t write_ok_start;
static uint32_t write_bypass_start;
static uint32_t write_lat_total_start;
static uint32_t write_max_phase;
static uint32_t last_wr_done;
static uint32_t crc_start;
static uint32_t unit_start;

/* ------------------------------------------------------------------------- */
/* USART2 transport                                                           */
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
static void post_cmd(uint16_t cmd) {
    uint16_t value = cmd;
    /* Unicast control write: the router echoes it, so the master has a real
     * acknowledgement instead of a fire-and-forget broadcast burst. */
    if (MbSched_PostWrite(&sched, 1u, MB_FC_WRITE_REGISTER, MB_RTR_CMD_REG, 1u, &value,
                          GetTick_ms()))
        g_mb5_cmd_posts++;
}

static void post_broadcast_write(uint16_t addr, uint16_t value) {
    if (MbSched_PostWrite(&sched, 0u, MB_FC_WRITE_REGISTER, addr, 1u, &value, GetTick_ms()))
        g_mb5_bcast_posts++;
}

static void post_config_burst(void) {
    post_cmd(MB_RTR_CMD_RESET);
    post_cmd(MB_RTR_CMD_N2_DELAY_60);
    post_cmd(MB_RTR_CMD_N2_BUSY_OFF);
    post_cmd(MB_RTR_CMD_N4_CLEAN);
    post_cmd(MB_RTR_CMD_NODE3_ONLINE);
    g_mb5_cfg_bursts++;
}

static void snap_ok(uint32_t dst[5]) {
    for (uint8_t u = 1u; u <= 4u; ++u)
        dst[u] = MbSched_NodeOk(&sched, u);
}

static void copy_ok_window(uint8_t unit, const uint32_t start[5], volatile uint32_t out[5]) {
    (void)unit;
    for (uint8_t u = 1u; u <= 4u; ++u)
        out[u] = MbSched_NodeOk(&sched, u) - start[u];
}

static void track_write(void) {
    uint32_t done = g_mb_stats.sched_writes_ok + g_mb_stats.sched_writes_fail;
    if (done == last_wr_done)
        return;
    last_wr_done = done;
    uint32_t latency = g_mb_stats.sched_write_latency_last_ms;
    if (g_mb5_phase == P_WRITE) {
        g_mb5_write_lat_last_ms = latency;
        if (latency > write_max_phase)
            write_max_phase = latency;
    }
}

static void finish_phase(uint32_t p) {
    switch (p) {
        case P_BASE:
            copy_ok_window(1u, wstart, g_mb5_base_ok);
            g_mb5_base_ok01 = g_mb5_base_ok[1];
            break;
        case P_NOBACK:
            copy_ok_window(1u, wstart, g_mb5_noback_ok);
            g_mb5_noback_ok01 = g_mb5_noback_ok[1];
            break;
        case P_BACK:
            copy_ok_window(1u, wstart, g_mb5_back_ok);
            g_mb5_back_ok01 = g_mb5_back_ok[1];
            break;
        case P_RECOVER:
            if (!g_mb5_recover_ok)
                g_mb5_recover_ms = 0xFFFFFFFFu;
            break;
        case P_WRITE:
            g_mb5_write_ok = g_mb_stats.sched_writes_ok - write_ok_start;
            g_mb5_write_bypass = g_mb_stats.sched_write_bypass - write_bypass_start;
            g_mb5_write_lat_total_ms =
                g_mb_stats.sched_write_latency_total_ms - write_lat_total_start;
            g_mb5_write_lat_max_ms = write_max_phase;
            break;
        case P_CRC:
            g_mb5_crc_rejects = g_mb_stats.sched_bad_crc - crc_start;
            g_mb5_crc_node1_ok = MbSched_NodeOk(&sched, 1u) - wstart[1];
            break;
        case P_UNIT:
            g_mb5_unit_rejects = g_mb_stats.sched_bad_unit - unit_start;
            g_mb5_unit_node1_ok = MbSched_NodeOk(&sched, 1u) - wstart[1];
            break;
        case P_BUSY:
            g_mb5_busy_node1_ok = MbSched_NodeOk(&sched, 1u) - wstart[1];
            break;
        default:
            break;
    }
}

static void enter_phase(uint32_t p, uint32_t now) {
    g_mb5_phase = p;
    phase_start = now;

    switch (p) {
        case P_BOOT:
            phase_end = now + 5000u;
            break;
        case P_BASE:
            post_cmd(MB_RTR_CMD_NODE3_ONLINE);
            for (uint8_t u = 1u; u <= 4u; ++u)
                MbSched_ForceNodeOnline(&sched, u, now);
            snap_ok(wstart);
            window_started = 1u;
            phase_end = now + MB5_BASE_MS;
            break;
        case P_NOBACK:
            post_cmd(MB_RTR_CMD_NODE3_OFFLINE);
            MbSched_SetBackoffEnabled(&sched, 0);
            for (uint8_t u = 1u; u <= 4u; ++u)
                MbSched_ForceNodeOnline(&sched, u, now);
            snap_ok(wstart);
            window_started = 0u;
            settle_end = now + MB5_SETTLE_MS;
            phase_end = settle_end + MB5_NOBACK_MS;
            break;
        case P_BACK:
            MbSched_SetBackoffEnabled(&sched, 1);
            for (uint8_t u = 1u; u <= 4u; ++u)
                MbSched_ForceNodeOnline(&sched, u, now);
            snap_ok(wstart);
            window_started = 1u;
            phase_end = now + MB5_BACK_MS;
            break;
        case P_RECOVER:
            post_cmd(MB_RTR_CMD_NODE3_ONLINE);
            MbSched_SetBackoffEnabled(&sched, 1);
            for (uint8_t u = 1u; u <= 2u; ++u)
                MbSched_ForceNodeOnline(&sched, u, now);
            MbSched_ForceNodeOnline(&sched, 4u, now);
            recover_start = now;
            recover_ok3 = MbSched_NodeOk(&sched, 3u);
            g_mb5_recover_ok = 0u;
            g_mb5_recover_ms = 0xFFFFFFFFu;
            phase_end = now + MB5_RECOVER_MS;
            break;
        case P_WRITE:
            snap_ok(wstart);
            write_next = now;
            write_seq = 0u;
            write_ok_start = g_mb_stats.sched_writes_ok;
            write_bypass_start = g_mb_stats.sched_write_bypass;
            write_lat_total_start = g_mb_stats.sched_write_latency_total_ms;
            write_max_phase = 0u;
            last_wr_done = g_mb_stats.sched_writes_ok + g_mb_stats.sched_writes_fail;
            phase_end = now + MB5_WRITE_MS;
            break;
        case P_CRC:
            post_cmd(MB_RTR_CMD_N4_BAD_CRC);
            MbSched_ForceNodeOnline(&sched, 4u, now);
            snap_ok(wstart);
            crc_start = g_mb_stats.sched_bad_crc;
            phase_end = now + MB5_E2_MS;
            break;
        case P_UNIT:
            post_cmd(MB_RTR_CMD_N4_WRONG_UNIT);
            MbSched_ForceNodeOnline(&sched, 4u, now);
            snap_ok(wstart);
            unit_start = g_mb_stats.sched_bad_unit;
            phase_end = now + MB5_E2_MS;
            break;
        case P_BUSY:
            post_cmd(MB_RTR_CMD_N2_BUSY_4);
            snap_ok(wstart);
            phase_end = now + MB5_E2_MS;
            break;
        case P_FINAL:
            post_cmd(MB_RTR_CMD_N4_CLEAN);
            post_cmd(MB_RTR_CMD_N2_DELAY_0);
            post_cmd(MB_RTR_CMD_N2_BUSY_OFF);
            post_cmd(MB_RTR_CMD_NODE3_ONLINE);
            /* Prove broadcast 0x00 silent write on the physical bus: every online
             * node must receive HR1=42 and the master must get zero reply. */
            post_broadcast_write(MB_HR_PERIOD, 42u);
            phase_end = now + MB5_FINAL_MS;
            break;
        case P_DONE:
        default:
            for (uint8_t u = 1u; u <= 4u; ++u) {
                g_mb5_node_ok[u] = MbSched_NodeOk(&sched, u);
                g_mb5_node_fail[u] = MbSched_NodeFail(&sched, u);
            }
            g_mb5_offline_events = g_mb_stats.sched_offline_events;
            g_mb5_restores = g_mb_stats.sched_restores;
            g_mb5_probe_attempts = g_mb_stats.sched_probe_attempts;
            g_mb5_probe_ok = g_mb_stats.sched_probe_ok;
            g_mb5_polls_ok = g_mb_stats.sched_polls_ok;
            g_mb5_polls_fail = g_mb_stats.sched_polls_fail;
            g_mb5_writes_ok = g_mb_stats.sched_writes_ok;
            g_mb5_writes_fail = g_mb_stats.sched_writes_fail;
            g_mb5_bad_crc_total = g_mb_stats.sched_bad_crc;
            g_mb5_bad_unit_total = g_mb_stats.sched_bad_unit;
            g_mb5_queue_left = (uint32_t)MbSched_PendingWrites(&sched);
            if (g_mb5_base_ok01 != 0u) {
                g_mb5_noback_ratio_permille = (g_mb5_noback_ok01 * 1000u) / g_mb5_base_ok01;
                g_mb5_back_ratio_permille = (g_mb5_back_ok01 * 1000u) / g_mb5_base_ok01;
            }
            g_mb5_done = 1u;
            break;
    }
}

/* ------------------------------------------------------------------------- */
/* Public entry points                                                        */
/* ------------------------------------------------------------------------- */
void Mb5_Init(void) {
    MbStats_Reset();
    MbMaster_Init(&master);
    MbMaster_SetTimeout(&master, MB5_TIMEOUT_MS);
    MbPort_Init();

    MbSched_Init(&sched, &master, &transport, NULL, GetTick_ms());
    MbSched_SetPollPeriod(&sched, MB5_POLL_MS);
    /* 5 ms inter-frame silence: comfortably above the 115200 baud t3.5 of
     * 1.75 ms and above the auto-direction RS485 module turnaround. */
    MbSched_SetFrameGap(&sched, 5u);
    MbSched_SetBackoffEnabled(&sched, 1);
    for (uint8_t u = 1u; u <= 4u; ++u) {
        (void)MbSched_AddNode(&sched, u, GetTick_ms());
        (void)MbSched_AddPoll(&sched, u, MB_FC_READ_HOLDING, 0u, 2u, GetTick_ms());
    }

    g_mb5_cfg_bursts = 0u;
    g_mb5_cmd_posts = 0u;
    g_mb5_bcast_posts = 0u;
    for (uint8_t u = 1u; u <= 4u; ++u) {
        g_mb5_base_ok[u] = 0u;
        g_mb5_noback_ok[u] = 0u;
        g_mb5_back_ok[u] = 0u;
        g_mb5_node_ok[u] = 0u;
        g_mb5_node_fail[u] = 0u;
    }
    g_mb5_phase = P_BOOT;
    g_mb5_done = 0u;
    g_mb5_recover_ms = 0xFFFFFFFFu;
    last_wr_done = 0u;

    OLED_Clear(&g_oled);
    OLED_ShowString(&g_oled, 0, 0, "MB5 SCHED TEST", OLED_8X16);
    OLED_ShowString(&g_oled, 0, 16, "RUNNING...", OLED_8X16);
    OLED_Update(&g_oled);

    enter_phase(P_BOOT, GetTick_ms());
}

void Mb5_Poll(void) {
    uint32_t now = GetTick_ms();

    if (g_mb5_done)
        return;

    (void)MbSched_Poll(&sched, now);
    track_write();

    if (g_mb5_phase == P_BOOT) {
        if (g_mb5_cfg_bursts == 0u && now - phase_start >= 1500u)
            post_config_burst();
        else if (g_mb5_cfg_bursts == 1u && now - phase_start >= 3000u)
            post_config_burst();
    }

    if (g_mb5_phase == P_NOBACK && !window_started && now - settle_end < 0x80000000u) {
        snap_ok(wstart);
        window_started = 1u;
    }

    if (g_mb5_phase == P_WRITE && now - write_next < 0x80000000u) {
        uint16_t value = (uint16_t)(0xA000u + (write_seq & 0x0FFFu));
        if (MbSched_PostWrite(&sched, 1u, MB_FC_WRITE_REGISTER, MB_HR_SCRATCH_HI, 1u, &value,
                              now)) {
            g_mb5_write_posts++;
            write_seq++;
        }
        write_next = now + 250u;
    }

    if (g_mb5_phase == P_RECOVER && !g_mb5_recover_ok && MbSched_NodeOk(&sched, 3u) > recover_ok3) {
        g_mb5_recover_ok = 1u;
        g_mb5_recover_ms = now - recover_start;
    }

    if (now - phase_end < 0x80000000u) {
        finish_phase(g_mb5_phase);
        uint32_t next = g_mb5_phase + 1u;
        if (next >= P_COUNT)
            next = P_DONE;
        enter_phase(next, now);
    }
}

#endif /* BSP_MB_SCHED_TEST */
