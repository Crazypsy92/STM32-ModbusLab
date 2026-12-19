#include "modbus_device.h"
#include "modbus_port.h"
#include "modbus_counter.h"
#include "modbus_param.h"
#include "modbus_cfg.h"
#include "modbus_wdg.h"
#include "bsp_includes.h"

#ifndef BSP_MB_MULTI_SLAVE
#define BSP_MB_MULTI_SLAVE 0
#endif

#ifndef BSP_MB_IWDG_ENABLE
#define BSP_MB_IWDG_ENABLE 0
#endif

#ifndef BSP_MODBUS_BAUD
#define BSP_MODBUS_BAUD 115200u
#endif

static uint8_t rx[MB_RTU_MAX_ADU], tx[MB_RTU_MAX_ADU];
static uint32_t sample_at, samples, heartbeat_at, key_at;
#if BSP_MODBUS_SLAVE_UI
static uint32_t ui_at;
#endif

static MbDevice *dev_ptr;

/* SWD / bus main-loop hang injection: write 1 to g_mb_hang_request from the
 * debugger, or FC06 CMD=0x00DD over the wire. The flag lives in RAM, so a
 * watchdog reset always clears it. */
volatile uint32_t g_mb_hang_request;

#if !BSP_MB_MULTI_SLAVE
static MbParam param;
static uint8_t factory_erase_pending;

static int param_apply(void *ctx, uint8_t unit, uint32_t baud) {
    (void)ctx;
    if (baud != MbPort_GetBaud()) {
        if (!MbPort_SetBaud(baud))
            return 0; /* port busy: caller retries */
    }
    Mb_SetUnit(dev_ptr, unit);
    dev_ptr->cfg_baud = baud;
    return 1;
}

static int param_persist(void *ctx, uint8_t unit, uint32_t baud) {
    (void)ctx;
    if (!MbCfg_Save(unit, baud)) {
        g_mb_stats.cfg_persist_errors++;
        return 0;
    }
    return 1;
}

static void param_service(uint32_t now) {
    if (MbPort_TxBusy() || !MbPort_RxIdle())
        return;

    if (factory_erase_pending) {
        /* Deferred out of the FC06 reply path: flash erase stalls the CPU and
         * would truncate the response if done while TX is still shifting. */
        (void)MbCfg_Erase();
        factory_erase_pending = 0u;
    }
    if (param.state == MB_PARAM_PENDING && MbParam_ApplyPending(&param, now)) {
        dev_ptr->cfg_baud = param.active_baud;
    }
    MbParam_Tick(&param, now);

    dev_ptr->cfg_state = (param.state == MB_PARAM_TRIAL)       ? MB_CFG_STATE_TRIAL
                         : (param.state == MB_PARAM_COMMITTED) ? MB_CFG_STATE_COMMITTED
                                                               : MB_CFG_STATE_IDLE;
    /* PENDING covers the time between the FC06 reply and the actual port
     * switch; TRIAL covers the confirmation window. Both must answer 06 to a
     * second baud/unit/factory request instead of echoing it as accepted. */
    dev_ptr->cfg_busy =
        (param.state == MB_PARAM_PENDING || param.state == MB_PARAM_TRIAL) ? 1u : 0u;
    dev_ptr->cfg_baud = param.active_baud;
    dev_ptr->cfg_rollbacks = (uint16_t)param.rollbacks;
    dev_ptr->cfg_commits = (uint16_t)param.commits;
    g_mb_stats.cfg_rollbacks = param.rollbacks;
    g_mb_stats.cfg_timeouts = param.timeouts;
    g_mb_stats.cfg_commits = param.commits;
}

static void param_device_command(void) {
    uint8_t cmd = dev_ptr->cfg_cmd;
    dev_ptr->cfg_cmd = MB_CFG_CMD_NONE;
    if (cmd == MB_CFG_CMD_NONE)
        return;

    if (cmd == MB_CFG_CMD_BAUD) {
        uint8_t unit = dev_ptr->unit_id;
        uint32_t baud = MB_HR_BAUD_FROM_CODE(dev_ptr->holding[MB_HR_CFG_BAUD]);
        if (MbParam_Request(&param, unit, baud)) {
            g_mb_stats.cfg_requests++;
            /* Mark the PENDING window before the next frame can arrive; the
             * service loop may still be blocked by the reply TX. */
            dev_ptr->cfg_busy = 1u;
        }
    } else if (cmd == MB_CFG_CMD_UNIT) {
        uint8_t unit = (uint8_t)dev_ptr->holding[MB_HR_CFG_UNIT];
        if (MbParam_Request(&param, unit, param.active_baud)) {
            g_mb_stats.cfg_requests++;
            dev_ptr->cfg_busy = 1u;
        }
    } else if (cmd == MB_CFG_CMD_COMMIT) {
        uint32_t was = param.commits;
        (void)MbParam_Confirm(&param, GetTick_ms());
        if (param.commits != was) {
            dev_ptr->cfg_commits = (uint16_t)param.commits;
            g_mb_stats.cfg_commits = param.commits;
            dev_ptr->cfg_busy = 0u; /* COMMITTED accepts a new request */
        }
    } else if (cmd == MB_CFG_CMD_FACTORY) {
        factory_erase_pending = 1u;
        if (MbParam_Factory(&param, MB_HR_CFG_UNIT_DEFAULT, MB_HR_CFG_BAUD_DEFAULT)) {
            g_mb_stats.cfg_requests++;
            dev_ptr->cfg_busy = 1u;
        }
    }
}
#endif

#if BSP_MB_MULTI_SLAVE
#include "modbus_router.h"

static MbRouter router;
static const uint8_t router_units[MB_RTR_NODES] = {1u, 2u, 3u, 4u};
static uint8_t pending[MB_RTU_MAX_ADU];
static uint16_t pending_len;
static uint32_t pending_due;
static uint8_t pending_active;

/* SWD-visible lab knobs and counters. The router is pure C; these globals are
 * the debugger-side control surface described in docs/hw_verify/stage5. */
volatile MbRouterConfig g_mbrtr_cfg;
volatile uint32_t g_mbrtr_cmd_frames;
volatile uint32_t g_mbrtr_raw_frames;
volatile uint32_t g_mbrtr_raw_unit0;
volatile uint32_t g_mbrtr_pending_cancels;
volatile uint32_t g_mbrtr_delayed_sent;
volatile uint32_t g_mbrtr_rx_node[MB_RTR_NODES];
volatile uint32_t g_mbrtr_rsp_node[MB_RTR_NODES];
#else
static MbDevice dev;
#endif

/* SWD escape hatch: write 1 to latch fault (exception 04), write 2 to clear.
 * The FC06 write to MB_HR_CMD provides the same hook over the physical bus. */
volatile uint32_t g_mb_fault_request;

#if BSP_MB_MULTI_SLAVE
static int time_reached(uint32_t now, uint32_t due) {
    return (int32_t)(now - due) >= 0;
}
#endif

static void refresh(uint32_t now) {
    if (dev_ptr->holding[MB_HR_ENABLE] && now - sample_at >= dev_ptr->holding[MB_HR_PERIOD]) {
        sample_at = now;
        ++samples;
    }
    if (now - heartbeat_at >= dev_ptr->holding[MB_HR_HEARTBEAT])
        heartbeat_at = now;
    if (now - key_at >= TICKS_INTERVAL) {
        key_at = now;
        button_ticks();
        Key_ProcessEvents();
    }
    /* Bit 0 is the actual active-low PC13 output; other bits are RAM fixtures. */
    dev_ptr->coils = (uint8_t)((dev_ptr->coils & 0xfeu) |
                               (!LL_GPIO_IsOutputPinSet(led_GPIO_Port, led_Pin) ? 1u : 0u));
    dev_ptr->discrete =
        (uint8_t)((!Read_Pin_Level(KEY_ID_1) ? 1u : 0u) | (!Read_Pin_Level(KEY_ID_2) ? 2u : 0u) |
                  (g_at24xx_online ? 4u : 0u));
    dev_ptr->input[0] = (uint16_t)(dev_ptr->holding[MB_HR_ENABLE] |
                                   (samples > dev_ptr->holding[MB_HR_THRESHOLD] ? 256u : 0u));
    dev_ptr->input[1] = (uint16_t)now;
    dev_ptr->input[2] = (uint16_t)(now >> 16);
}

#if BSP_MODBUS_SLAVE_UI
typedef struct {
    char *buf;
    uint32_t cap;
    uint32_t len;
} LineBuf;

static void line_reset(LineBuf *line, char *buf, uint32_t cap) {
    line->buf = buf;
    line->cap = cap;
    line->len = 0u;
    if (cap != 0u)
        buf[0] = '\0';
}

static void line_putc(LineBuf *line, char ch) {
    if (line->len + 1u < line->cap) {
        line->buf[line->len++] = ch;
        line->buf[line->len] = '\0';
    }
}

static void line_puts(LineBuf *line, const char *text) {
    while (*text != '\0')
        line_putc(line, *text++);
}

static void line_put_u32(LineBuf *line, uint32_t value) {
    char digits[10];
    uint32_t count = 0u;
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0u);
    while (count != 0u)
        line_putc(line, digits[--count]);
}

static void line_put_hex2(LineBuf *line, uint32_t value) {
    static const char hex[] = "0123456789ABCDEF";
    line_putc(line, hex[(value >> 4) & 0x0Fu]);
    line_putc(line, hex[value & 0x0Fu]);
}

static void show_line(uint8_t y, const char *text) {
    memset(g_oled.DisplayBuf[y / 8], 0, sizeof(g_oled.DisplayBuf[0]));
    memset(g_oled.DisplayBuf[y / 8 + 1], 0, sizeof(g_oled.DisplayBuf[0]));
    OLED_ShowString(&g_oled, 0, y, (char *)text, OLED_8X16);
    OLED_UpdateArea(&g_oled, 0, y, 128, 16);
}

static void ui_refresh(uint32_t now) {
    if (now - ui_at < 500u)
        return;
    ui_at = now;
    char line[24];
    LineBuf out;
#if BSP_MB_MULTI_SLAVE
    line_reset(&out, line, sizeof(line));
    line_puts(&out, "SLAVE 1-4 ");
    line_put_u32(&out, MbPort_GetBaud());
#else
    line_reset(&out, line, sizeof(line));
    line_puts(&out, "SLAVE ");
    line_put_hex2(&out, dev_ptr->unit_id);
    line_putc(&out, ' ');
    line_put_u32(&out, MbPort_GetBaud());
#endif
    show_line(0, line);
    line_reset(&out, line, sizeof(line));
    line_puts(&out, "REQ ");
    line_put_u32(&out, g_mb_stats.requests);
    show_line(16, line);
    line_reset(&out, line, sizeof(line));
    line_puts(&out, "RSP ");
    line_put_u32(&out, g_mb_stats.responses);
    line_puts(&out, " ERR ");
    line_put_u32(&out, g_mb_stats.errors);
    show_line(32, line);
#if BSP_MB_MULTI_SLAVE
    line_reset(&out, line, sizeof(line));
    line_puts(&out, "CMD ");
    line_put_u32(&out, router.cmd_count);
    line_puts(&out, " SLT3 ");
    line_put_u32(&out, router.silent_count[2]);
#else
    line_reset(&out, line, sizeof(line));
    line_puts(&out, "CRC ");
    line_put_u32(&out, g_mb_stats.crc_errors);
    line_puts(&out, " UE ");
    line_put_u32(&out, g_mb_stats.uart_errors);
#endif
    show_line(48, line);
}
#endif /* BSP_MODBUS_SLAVE_UI */

void MbApp_Init(void) {
    MbStats_Reset();
    MbWdg_PublishResetStats();

#if !BSP_MB_MULTI_SLAVE
    uint8_t boot_unit = (uint8_t)BSP_MODBUS_UNIT_ID;
    uint32_t boot_baud = (uint32_t)BSP_MODBUS_BAUD;

    /* Factory recovery: hold KEY1 during reset. Done before the IWDG starts
     * and before the port is configured, so a wrong saved baud can never lock
     * the board out of the boot loader / factory path. */
    if (MbCfg_FactoryKeyHeld(800u)) {
        (void)MbCfg_Erase();
    } else {
        MbCfgImage img;
        if (MbCfg_Load(&img)) {
            boot_unit = img.unit;
            boot_baud = img.baud;

            g_mb_stats.cfg_loaded = 1u;
        }
    }

    Mb_Init(&dev);
    Mb_SetUnit(&dev, boot_unit);
    dev_ptr = &dev;
    MbCounter_Init(MB_COUNTER_SEED_CARRY);
    Mb_SetCounterHook(&dev, MbCounter_Snapshot);
    sample_at = heartbeat_at = key_at = GetTick_ms();
    samples = 0u;
    MbPort_Init();
    if (boot_baud != MbPort_GetBaud() && !MbPort_SetBaud(boot_baud)) {
        boot_baud = MbPort_GetBaud(); /* keep the compiled default */
        boot_unit = dev.unit_id;
    }
    Mb_SetUnit(&dev, boot_unit);
    dev.cfg_baud = boot_baud;
    dev.holding[MB_HR_CFG_BAUD] = MB_HR_BAUD_CODE(boot_baud);
    dev.cfg_rst_cause = (uint16_t)g_mb_reset.flags;
    MbParam_Init(&param, boot_unit, boot_baud, MB_PARAM_TRIAL_MS_DEFAULT, param_apply,
                 param_persist, NULL);
#else
    MbRouter_Init(&router, router_units);
    MbRouter_DefaultConfig(&g_mbrtr_cfg);
    dev_ptr = &router.dev[0];
    for (uint8_t i = 0u; i < MB_RTR_NODES; ++i)
        Mb_SetCounterHook(&router.dev[i], MbCounter_Snapshot);
    pending_len = 0u;
    pending_due = 0u;
    pending_active = 0u;
    g_mbrtr_cmd_frames = 0u;
    g_mbrtr_raw_frames = 0u;
    g_mbrtr_raw_unit0 = 0u;
    g_mbrtr_pending_cancels = 0u;
    g_mbrtr_delayed_sent = 0u;
    for (uint8_t i = 0u; i < MB_RTR_NODES; ++i) {
        g_mbrtr_rx_node[i] = 0u;
        g_mbrtr_rsp_node[i] = 0u;
    }
#endif
#if !BSP_MB_MULTI_SLAVE
    refresh(key_at);
#else
    MbCounter_Init(MB_COUNTER_SEED_CARRY);
    sample_at = heartbeat_at = key_at = GetTick_ms();
    samples = 0u;
    refresh(key_at);
    MbPort_Init();
#endif
    OLED_Clear(&g_oled);
#if BSP_MODBUS_SLAVE_UI
    ui_at = GetTick_ms();
    ui_refresh(ui_at + 500u);
#endif
}

void MbApp_Poll(void) {
    uint32_t now = GetTick_ms();
    size_t n, reply = 0u;
    uint8_t old_coils;

#if BSP_MB_IWDG_ENABLE
    if (g_mb_hang_request != 0u || dev_ptr->hang_request != 0u) {
        g_mb_hang_request = 0u;
        dev_ptr->hang_request = 0u;
        g_mb_stats.hang_injections++;
        /* Main-loop stall injection: interrupts keep running, but the feed
         * below is never reached. The IWDG must reset the MCU. */
        for (;;) {
        }
    }
    MbWdg_Feed();
#endif

#if !BSP_MB_MULTI_SLAVE
    param_service(now);
#endif

    if (g_mb_fault_request != 0u) {
        Mb_SetFault(dev_ptr, g_mb_fault_request == 1u ? 1u : 0u);
        g_mb_fault_request = 0u;
    }
    g_mb_stats.errors += MbPort_TakeErrors();
    refresh(now);
#if BSP_MODBUS_SLAVE_UI
    ui_refresh(now);
#endif

#if BSP_MB_MULTI_SLAVE
    /* A node-2 response may have been scheduled 30..60 ms later. Sending it is
     * still non-blocking: the main loop retries until the UART is idle. */
    if (pending_active && time_reached(now, pending_due)) {
        if (MbPort_SendAsync(pending, pending_len)) {
            pending_active = 0u;
            g_mbrtr_delayed_sent++;
        }
    }
#endif

    n = MbPort_Receive(rx);
    if (!n)
        return;
    old_coils = dev_ptr->coils;

#if BSP_MB_MULTI_SLAVE
    g_mbrtr_raw_frames++;
    if (rx[0] == 0u)
        g_mbrtr_raw_unit0++;
    /* A late/retried master request invalidates the older queued reply; drop
     * it instead of sending a stale frame into the new transaction. */
    if (pending_active) {
        pending_active = 0u;
        g_mbrtr_pending_cancels++;
    }
    size_t ctl_len = 0u;
    if (MbRouter_ControlFrame(&router, &g_mbrtr_cfg, rx, n, tx, &ctl_len)) {
        g_mbrtr_cmd_frames++;
        if (ctl_len != 0u && !MbPort_SendAsync(tx, ctl_len))
            ++g_mb_stats.slave_tx_drops;
        return;
    }

    MbRouterReply rep;
    reply = MbRouter_Process(&router, &g_mbrtr_cfg, rx, n, tx, &rep);
    for (uint8_t i = 0u; i < MB_RTR_NODES; ++i) {
        g_mbrtr_rx_node[i] = router.rx_count[i];
        g_mbrtr_rsp_node[i] = router.rsp_count[i];
    }
    if (reply != 0u) {
        if (rep.delay_ms != 0u) {
            memcpy(pending, tx, reply);
            pending_len = (uint16_t)reply;
            pending_due = now + rep.delay_ms;
            pending_active = 1u;
        } else if (!MbPort_SendAsync(tx, reply)) {
            ++g_mb_stats.slave_tx_drops;
        }
    }
#else
    reply = Mb_Process(dev_ptr, rx, n, tx);
    if (reply != 0u) {
        if (MbPort_SendAsync(tx, reply)) {
            /* Only arm a parameter change after its confirm frame was queued;
             * the actual port switch waits for TC in param_service(). */
            param_device_command();
        } else {
            dev_ptr->cfg_cmd = MB_CFG_CMD_NONE;
            ++g_mb_stats.slave_tx_drops;
        }
    } else {
        dev_ptr->cfg_cmd = MB_CFG_CMD_NONE;
    }
#endif

    if (((old_coils ^ dev_ptr->coils) & 1u) != 0u) {
        if ((dev_ptr->coils & 1u) != 0u)
            LL_GPIO_ResetOutputPin(led_GPIO_Port, led_Pin);
        else
            LL_GPIO_SetOutputPin(led_GPIO_Port, led_Pin);
    }
}
