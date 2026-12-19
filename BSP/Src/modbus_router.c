#include "modbus_router.h"

#include <string.h>

static uint16_t be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static int is_write_fc(uint8_t fc) {
    return fc == MB_FC_WRITE_COIL || fc == MB_FC_WRITE_REGISTER || fc == MB_FC_WRITE_COILS ||
           fc == MB_FC_WRITE_REGISTERS;
}

void MbRouter_DefaultConfig(volatile MbRouterConfig *cfg) {
    if (cfg == NULL)
        return;
    cfg->node2_delay_ms = 0u;
    cfg->node2_busy_every = 0u;
    cfg->node3_online = 1u;
    cfg->node4_bad_crc = 0u;
    cfg->node4_wrong_unit = 0u;
    cfg->node4_wrong_unit_id = MB_RTR_DEFAULT_WRONG_UNIT;
}

void MbRouter_Init(MbRouter *r, const uint8_t units[MB_RTR_NODES]) {
    if (r == NULL || units == NULL)
        return;
    memset(r, 0, sizeof(*r));
    for (uint8_t i = 0u; i < MB_RTR_NODES; ++i) {
        r->units[i] = units[i];
        Mb_Init(&r->dev[i]);
        Mb_SetUnit(&r->dev[i], units[i]);
        /* Distinct, observable defaults prove that a read/write really hit
         * the addressed node and did not leak into a neighbour's map. */
        r->dev[i].holding[MB_HR_PERIOD] = (uint16_t)(10u * (i + 1u));
    }
}

static int find_node(const MbRouter *r, uint8_t unit) {
    for (uint8_t i = 0u; i < MB_RTR_NODES; ++i) {
        if (r->units[i] == unit)
            return (int)i;
    }
    return -1;
}

int MbRouter_Command(MbRouter *r, volatile MbRouterConfig *cfg, uint16_t cmd) {
    if (cfg == NULL)
        return 0;

    switch (cmd) {
        case MB_RTR_CMD_RESET:
            MbRouter_DefaultConfig(cfg);
            break;
        case MB_RTR_CMD_NODE3_OFFLINE:
            cfg->node3_online = 0u;
            break;
        case MB_RTR_CMD_NODE3_ONLINE:
            cfg->node3_online = 1u;
            break;
        case MB_RTR_CMD_N2_DELAY_0:
            cfg->node2_delay_ms = 0u;
            break;
        case MB_RTR_CMD_N2_DELAY_30:
            cfg->node2_delay_ms = 30u;
            break;
        case MB_RTR_CMD_N2_DELAY_60:
            cfg->node2_delay_ms = 60u;
            break;
        case MB_RTR_CMD_N2_BUSY_OFF:
            cfg->node2_busy_every = 0u;
            break;
        case MB_RTR_CMD_N2_BUSY_4:
            cfg->node2_busy_every = 4u;
            break;
        case MB_RTR_CMD_N4_CLEAN:
            cfg->node4_bad_crc = 0u;
            cfg->node4_wrong_unit = 0u;
            break;
        case MB_RTR_CMD_N4_BAD_CRC:
            cfg->node4_bad_crc = 1u;
            cfg->node4_wrong_unit = 0u;
            break;
        case MB_RTR_CMD_N4_WRONG_UNIT:
            cfg->node4_bad_crc = 0u;
            cfg->node4_wrong_unit = 1u;
            break;
        case MB_RTR_CMD_N4_BOTH:
            cfg->node4_bad_crc = 1u;
            cfg->node4_wrong_unit = 1u;
            break;
        default:
            return 0;
    }
    if (r != NULL)
        r->cmd_count++;
    return 1;
}

int MbRouter_ControlFrame(MbRouter *r, volatile MbRouterConfig *cfg, const uint8_t *rx, size_t len,
                          uint8_t tx[MB_RTU_MAX_ADU], size_t *out_len) {
    MbAdu adu;

    if (out_len != NULL)
        *out_len = 0u;
    if (r == NULL || cfg == NULL || rx == NULL || tx == NULL)
        return 0;
    if (Mb_AduParse(rx, len, &adu) != MB_ADU_OK)
        return 0;
    if (adu.fc != MB_FC_WRITE_REGISTER || adu.data_len != 4u || be16(adu.data) != MB_RTR_CMD_REG)
        return 0;
    if (adu.unit != MB_BROADCAST_ID && find_node(r, adu.unit) < 0)
        return 0;

    g_mb_stats.frames_rx++;
    g_mb_stats.requests++; /* router-level request, no node map */
    if (adu.unit == MB_BROADCAST_ID) {
        g_mb_stats.broadcast_writes++;
        if (!MbRouter_Command(r, cfg, be16(adu.data + 2u)))
            g_mb_stats.errors++;
        return 1;
    }

    /* Unicast control: apply the command and echo it like a normal FC06, so
     * the master gets a deterministic acknowledgement. */
    if (!MbRouter_Command(r, cfg, be16(adu.data + 2u)))
        g_mb_stats.errors++;
    memcpy(tx, rx, 6u);
    size_t n = Mb_AduFinish(tx, 6u);
    g_mb_stats.responses++;
    if (out_len != NULL)
        *out_len = n;
    return 1;
}

static size_t route_broadcast(MbRouter *r, const volatile MbRouterConfig *cfg, const uint8_t *rx,
                              size_t len, uint8_t tx[MB_RTU_MAX_ADU], MbRouterReply *reply) {
    MbAdu adu;

    if (Mb_AduParse(rx, len, &adu) != MB_ADU_OK)
        return 0u;

    if (!is_write_fc(adu.fc)) {
        g_mb_stats.frames_rx++;
        g_mb_stats.ignored_frames++;
        reply->silent = 1u;
        reply->node = MB_RTR_NODE_NONE;
        return 0u;
    }

    /* Every online node executes the broadcast write. Each Mb_Process call
     * accounts one logical request; the physical frame therefore appears once
     * per powered node, which is the honest multi-node view. */
    for (uint8_t i = 0u; i < MB_RTR_NODES; ++i) {
        if (i == 2u && cfg->node3_online == 0u)
            continue;
        r->rx_count[i]++;
        (void)Mb_Process(&r->dev[i], rx, len, tx);
    }
    reply->silent = 1u; /* broadcast never answers */
    reply->node = MB_RTR_NODE_NONE;
    return 0u;
}

size_t MbRouter_Process(MbRouter *r, const volatile MbRouterConfig *cfg, const uint8_t *rx,
                        size_t len, uint8_t tx[MB_RTU_MAX_ADU], MbRouterReply *reply) {
    MbRouterReply local;
    MbAdu adu;
    MbAduStatus status;
    int index;
    size_t out;

    if (reply == NULL)
        reply = &local;
    memset(reply, 0, sizeof(*reply));
    reply->node = MB_RTR_NODE_NONE;

    if (r == NULL || cfg == NULL || rx == NULL || tx == NULL)
        return 0u;

    status = Mb_AduParse(rx, len, &adu);
    if (status != MB_ADU_OK) {
        g_mb_stats.frames_rx++;
        if (status == MB_ADU_BAD_CRC)
            g_mb_stats.crc_errors++;
        else
            g_mb_stats.frame_errors++;
        g_mb_stats.errors++;
        reply->silent = 1u;
        return 0u;
    }

    if (adu.unit == MB_BROADCAST_ID)
        return route_broadcast(r, cfg, rx, len, tx, reply);

    index = find_node(r, adu.unit);
    if (index < 0) {
        g_mb_stats.frames_rx++;
        g_mb_stats.ignored_frames++;
        r->unknown_unit_count++;
        reply->silent = 1u;
        return 0u;
    }

    if (index == 2 && cfg->node3_online == 0u) {
        g_mb_stats.frames_rx++;
        g_mb_stats.ignored_frames++;
        r->silent_count[2]++;
        reply->silent = 1u;
        reply->node = (uint8_t)index;
        return 0u;
    }

    r->rx_count[index]++;

    if (index == 1 && cfg->node2_busy_every != 0u) {
        r->node2_seq++;
        if ((r->node2_seq % cfg->node2_busy_every) == 0u) {
            /* A busy slave must not execute the write: answer 0x06 without
             * touching the node map. */
            g_mb_stats.frames_rx++;
            g_mb_stats.requests++;
            g_mb_stats.errors++;
            g_mb_stats.exception_replies++;
            g_mb_stats.responses++;
            r->dev[1].holding[MB_HR_STATUS_LAST_EX] = MB_EX_SLAVE_BUSY;
            r->busy_count++;
            out = Mb_AduException(tx, r->units[1], adu.fc, MB_EX_SLAVE_BUSY);
            reply->busy = 1u;
            reply->node = (uint8_t)index;
            reply->len = (uint16_t)out;
            reply->delay_ms = (uint16_t)cfg->node2_delay_ms;
            if (reply->delay_ms != 0u)
                r->delayed_count++;
            return out;
        }
    }

    out = Mb_Process(&r->dev[index], rx, len, tx);
    reply->node = (uint8_t)index;
    if (out == 0u) {
        reply->silent = 1u;
        return 0u;
    }

    if (index == 3 && cfg->node4_wrong_unit != 0u) {
        uint8_t unit = (uint8_t)cfg->node4_wrong_unit_id;
        if (unit == 0u || unit > 247u)
            unit = MB_RTR_DEFAULT_WRONG_UNIT;
        tx[0] = unit;
        (void)Mb_AduFinish(tx, out - 2u); /* keep the frame CRC-valid */
        r->wrong_unit_count++;
        reply->wrong_unit = 1u;
    }
    if (index == 3 && cfg->node4_bad_crc != 0u) {
        tx[out - 1u] ^= 0x01u; /* CRC now fails */
        r->bad_crc_count++;
        reply->bad_crc = 1u;
    }

    if (index == 1 && cfg->node2_delay_ms != 0u) {
        reply->delay_ms = (uint16_t)cfg->node2_delay_ms;
        r->delayed_count++;
    }

    r->rsp_count[index]++;
    reply->len = (uint16_t)out;
    return out;
}
