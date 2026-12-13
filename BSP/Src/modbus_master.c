#include "modbus.h"
#include "modbus_rtt.h"

#include <string.h>

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static int can_start(const MbMaster *m)
{
    return m->state == MB_MASTER_IDLE || m->state == MB_MASTER_DONE;
}

static void finish(MbMaster *m, uint8_t result)
{
    m->state = MB_MASTER_DONE;
    m->result = result;
    switch (result) {
    case MB_MRES_OK:
        if (m->broadcast)
            g_mb_stats.master_broadcasts++;
        else
            g_mb_stats.master_ok++;
        break;
    case MB_MRES_TIMEOUT:
        g_mb_stats.master_timeouts++;
        break;
    case MB_MRES_CRC:
        g_mb_stats.master_crc_errors++;
        break;
    case MB_MRES_EXCEPTION:
        g_mb_stats.master_exceptions++;
        break;
    case MB_MRES_TX:
        g_mb_stats.master_tx_errors++;
        break;
    case MB_MRES_UNIT:
    case MB_MRES_FC:
    case MB_MRES_FRAME:
        g_mb_stats.master_bad_frames++;
        break;
    default:
        break;
    }
}

void MbMaster_Init(MbMaster *m)
{
    if (m == NULL)
        return;
    memset(m, 0, sizeof(*m));
    m->state = MB_MASTER_IDLE;
    m->result = MB_MRES_OK;
    m->timeout_ms = 500u;
}

void MbMaster_SetTimeout(MbMaster *m, uint32_t timeout_ms)
{
    if (m != NULL && timeout_ms != 0u)
        m->timeout_ms = timeout_ms;
}

int MbMaster_Busy(const MbMaster *m)
{
    return m != NULL &&
           (m->state == MB_MASTER_SENDING || m->state == MB_MASTER_WAITING);
}

int MbMaster_Result(const MbMaster *m)
{
    if (m == NULL)
        return MB_MRES_PARAM;
    if (m->state == MB_MASTER_SENDING || m->state == MB_MASTER_WAITING)
        return MB_MRES_BUSY;
    return m->result;
}

uint8_t MbMaster_ExceptionCode(const MbMaster *m)
{
    return m == NULL ? 0u : m->exception;
}

const uint8_t *MbMaster_Data(const MbMaster *m)
{
    return m == NULL ? NULL : m->rsp + 3u;
}

uint16_t MbMaster_DataLen(const MbMaster *m)
{
    if (m == NULL || m->rsp_len < 5u)
        return 0u;
    return (uint16_t)(m->rsp_len - 5u);
}

const uint8_t *MbMaster_Pdu(const MbMaster *m)
{
    return m == NULL ? NULL : m->rsp + 2u;
}

uint16_t MbMaster_PduLen(const MbMaster *m)
{
    if (m == NULL || m->rsp_len < 4u)
        return 0u;
    return (uint16_t)(m->rsp_len - 4u);
}

/* Common start: the ADU is already built in m->adu. */
static int begin(MbMaster *m, uint8_t unit, uint8_t fc, uint16_t addr,
                 uint16_t qty, uint16_t value, int expect_reply)
{
    if (!can_start(m))
        return 0;
    m->unit = unit;
    m->fc = fc;
    m->addr = addr;
    m->qty = qty;
    m->value = value;
    m->broadcast = (uint8_t)((unit == MB_BROADCAST_ID || !expect_reply) ? 1u : 0u);
    m->exception = 0u;
    m->rsp_len = 0u;
    m->send_started = 0u;
    m->result = MB_MRES_OK;
    m->state = MB_MASTER_SENDING;
    g_mb_stats.master_requests++;
    return 1;
}

int MbMaster_Read(MbMaster *m, uint8_t unit, uint8_t fc, uint16_t addr,
                  uint16_t qty)
{
    if (m == NULL || fc < MB_FC_READ_COILS || fc > MB_FC_READ_INPUT ||
        unit > 247u)
        return 0;
    if (!can_start(m))
        return 0;
    m->adu[0] = unit;
    m->adu[1] = fc;
    put16(m->adu + 2u, addr);
    put16(m->adu + 4u, qty);
    size_t len = Mb_AduFinish(m->adu, 6u);
    if (len == 0u)
        return 0;
    m->adu_len = (uint16_t)len;
    return begin(m, unit, fc, addr, qty, 0u, 1);
}

int MbMaster_WriteCoil(MbMaster *m, uint8_t unit, uint16_t addr, int on)
{
    if (m == NULL || unit > 247u)
        return 0;
    if (!can_start(m))
        return 0;
    uint16_t value = on ? 0xff00u : 0x0000u;
    m->adu[0] = unit;
    m->adu[1] = MB_FC_WRITE_COIL;
    put16(m->adu + 2u, addr);
    put16(m->adu + 4u, value);
    size_t len = Mb_AduFinish(m->adu, 6u);
    if (len == 0u)
        return 0;
    m->adu_len = (uint16_t)len;
    return begin(m, unit, MB_FC_WRITE_COIL, addr, 1u, value, 1);
}

int MbMaster_WriteRegister(MbMaster *m, uint8_t unit, uint16_t addr,
                           uint16_t value)
{
    if (m == NULL || unit > 247u)
        return 0;
    if (!can_start(m))
        return 0;
    m->adu[0] = unit;
    m->adu[1] = MB_FC_WRITE_REGISTER;
    put16(m->adu + 2u, addr);
    put16(m->adu + 4u, value);
    size_t len = Mb_AduFinish(m->adu, 6u);
    if (len == 0u)
        return 0;
    m->adu_len = (uint16_t)len;
    return begin(m, unit, MB_FC_WRITE_REGISTER, addr, 1u, value, 1);
}

int MbMaster_WriteCoils(MbMaster *m, uint8_t unit, uint16_t addr,
                        uint16_t qty, const uint8_t *packed)
{
    if (m == NULL || packed == NULL || qty == 0u || qty > 1968u ||
        unit > 247u)
        return 0;
    if (!can_start(m))
        return 0;
    uint16_t bytes = (uint16_t)((qty + 7u) / 8u);
    if (bytes > MB_RTU_MAX_ADU - 9u)
        return 0;
    m->adu[0] = unit;
    m->adu[1] = MB_FC_WRITE_COILS;
    put16(m->adu + 2u, addr);
    put16(m->adu + 4u, qty);
    m->adu[6] = (uint8_t)bytes;
    memcpy(m->adu + 7u, packed, bytes);
    size_t len = Mb_AduFinish(m->adu, (size_t)7u + bytes);
    if (len == 0u)
        return 0;
    m->adu_len = (uint16_t)len;
    return begin(m, unit, MB_FC_WRITE_COILS, addr, qty, 0u, 1);
}

int MbMaster_WriteRegisters(MbMaster *m, uint8_t unit, uint16_t addr,
                            uint16_t qty, const uint16_t *values)
{
    if (m == NULL || values == NULL || qty == 0u || qty > 123u ||
        unit > 247u)
        return 0;
    if (!can_start(m))
        return 0;
    m->adu[0] = unit;
    m->adu[1] = MB_FC_WRITE_REGISTERS;
    put16(m->adu + 2u, addr);
    put16(m->adu + 4u, qty);
    m->adu[6] = (uint8_t)(2u * qty);
    for (uint16_t j = 0u; j < qty; ++j)
        put16(m->adu + 7u + 2u * j, values[j]);
    size_t len = Mb_AduFinish(m->adu, 7u + 2u * (size_t)qty);
    if (len == 0u)
        return 0;
    m->adu_len = (uint16_t)len;
    return begin(m, unit, MB_FC_WRITE_REGISTERS, addr, qty, 0u, 1);
}

int MbMaster_Diagnostics(MbMaster *m, uint8_t unit, uint16_t sub,
                         const uint8_t *data, uint16_t data_len)
{
    if (m == NULL || unit > 247u || data_len > 250u ||
        (data_len != 0u && data == NULL))
        return 0;
    if (!can_start(m))
        return 0;
    m->adu[0] = unit;
    m->adu[1] = MB_FC_DIAGNOSTICS;
    put16(m->adu + 2u, sub);
    if (data_len != 0u)
        memcpy(m->adu + 4u, data, data_len);
    size_t len = Mb_AduFinish(m->adu, 4u + (size_t)data_len);
    if (len == 0u)
        return 0;
    m->adu_len = (uint16_t)len;
    return begin(m, unit, MB_FC_DIAGNOSTICS, sub, data_len, 0u, 1);
}

int MbMaster_StartRaw(MbMaster *m, const uint8_t *adu, size_t len,
                      int expect_reply)
{
    if (m == NULL || adu == NULL || len < MB_RTU_MIN_ADU ||
        len > MB_RTU_MAX_ADU)
        return 0;
    if (!can_start(m))
        return 0;
    memcpy(m->adu, adu, len);
    m->adu_len = (uint16_t)len;
    uint8_t unit = adu[0];
    uint8_t fc = adu[1];
    return begin(m, unit, fc, 0u, 0u, 0u, expect_reply);
}

static int check_response(MbMaster *m, size_t len)
{
    MbAdu adu;
    MbAduStatus status = Mb_AduParse(m->rsp, len, &adu);
    if (status == MB_ADU_BAD_CRC)
        return MB_MRES_CRC;
    if (status != MB_ADU_OK)
        return MB_MRES_FRAME;
    if (adu.unit != m->unit)
        return MB_MRES_UNIT;
    if ((adu.fc & 0x80u) != 0u) {
        if (adu.data_len != 1u)
            return MB_MRES_FRAME;
        m->exception = adu.data[0];
        return MB_MRES_EXCEPTION;
    }
    if (adu.fc != m->fc)
        return MB_MRES_FC;

    if (m->fc >= MB_FC_READ_COILS && m->fc <= MB_FC_READ_INPUT) {
        if (adu.data_len < 1u)
            return MB_MRES_FRAME;
        uint16_t bytes = adu.data[0];
        if (adu.data_len != (uint16_t)(1u + bytes))
            return MB_MRES_FRAME;
        uint16_t need = m->fc <= MB_FC_READ_DISCRETE
                            ? (uint16_t)((m->qty + 7u) / 8u)
                            : (uint16_t)(2u * m->qty);
        if (bytes != need)
            return MB_MRES_FRAME;
    } else if (m->fc == MB_FC_WRITE_COIL ||
               m->fc == MB_FC_WRITE_REGISTER) {
        if (adu.data_len != 4u)
            return MB_MRES_FRAME;
        if (be16(adu.data) != m->addr || be16(adu.data + 2u) != m->value)
            return MB_MRES_FRAME;
    } else if (m->fc == MB_FC_WRITE_COILS ||
               m->fc == MB_FC_WRITE_REGISTERS) {
        if (adu.data_len != 4u)
            return MB_MRES_FRAME;
        if (be16(adu.data) != m->addr || be16(adu.data + 2u) != m->qty)
            return MB_MRES_FRAME;
    } else if (m->fc == MB_FC_DIAGNOSTICS) {
        if (adu.data_len < 2u)
            return MB_MRES_FRAME;
        if (be16(adu.data) != m->addr)
            return MB_MRES_FRAME;
        if (m->addr == MB_DIAG_RETURN_QUERY) {
            if (adu.data_len != (uint16_t)(2u + m->qty))
                return MB_MRES_FRAME;
            if (m->qty != 0u &&
                memcmp(adu.data + 2u, m->adu + 4u, m->qty) != 0)
                return MB_MRES_FRAME;
        } else if (m->addr == MB_DIAG_CLEAR_COUNTERS) {
            if (adu.data_len != 2u)
                return MB_MRES_FRAME;
        } else if (m->addr >= MB_DIAG_BUS_MESSAGE_COUNT &&
                   m->addr <= MB_DIAG_SERVER_NO_RESPONSE) {
            if (adu.data_len != 4u)
                return MB_MRES_FRAME;
        } else if (m->addr == MB_DIAG_LAB_SNAPSHOT) {
            if (adu.data_len != (uint16_t)(2u + 4u * MB_DIAG_LAB_WORDS))
                return MB_MRES_FRAME;
        } else {
            return MB_MRES_FRAME;
        }
    } else {
        return MB_MRES_FC;
    }
    m->rsp_len = (uint16_t)len;
    return MB_MRES_OK;
}

static void publish_rtt(void)
{
    g_mb_stats.rtt_samples = g_mb_rtt.samples;
    g_mb_stats.rtt_min_us = g_mb_rtt.min_us;
    g_mb_stats.rtt_max_us = g_mb_rtt.max_us;
    g_mb_stats.rtt_p50_us = g_mb_rtt.p50_us;
    g_mb_stats.rtt_p99_us = g_mb_rtt.p99_us;
    g_mb_stats.rtt_hist_overflow = g_mb_rtt.overflow;
}

int MbMaster_Poll(MbMaster *m, const MbTransport *tr, void *ctx)
{
    if (m == NULL || tr == NULL || tr->send == NULL || tr->now_ms == NULL)
        return 1;
    if (m->state == MB_MASTER_IDLE)
        return 0;
    if (m->state == MB_MASTER_DONE)
        return 1;

    if (m->state == MB_MASTER_SENDING) {
        if (!m->send_started) {
            if (tr->send(ctx, m->adu, m->adu_len) != 0) {
                finish(m, MB_MRES_TX);
                return 1;
            }
            m->send_started = 1u;
        }
        if (tr->tx_busy != NULL && tr->tx_busy(ctx))
            return 0;
        if (m->broadcast) {
            finish(m, MB_MRES_OK);
            return 1;
        }
        m->wait_start_ms = tr->now_ms(ctx);
        m->wait_start_us = (tr->now_us != NULL) ? tr->now_us(ctx) : 0u;
        m->state = MB_MASTER_WAITING;
        return 0;
    }

    /* MB_MASTER_WAITING */
    if (tr->recv != NULL) {
        size_t n = tr->recv(ctx, m->rsp, sizeof(m->rsp));
        if (n != 0u) {
            uint8_t result = (uint8_t)check_response(m, n);
            if (tr->now_us != NULL &&
                (result == MB_MRES_OK || result == MB_MRES_EXCEPTION)) {
                uint32_t now_us = tr->now_us(ctx);
                MbRtt_Add(&g_mb_rtt, now_us - m->wait_start_us);
                publish_rtt();
            }
            finish(m, result);
            return 1;
        }
    }
    if ((uint32_t)(tr->now_ms(ctx) - m->wait_start_ms) >= m->timeout_ms) {
        finish(m, MB_MRES_TIMEOUT);
        return 1;
    }
    return 0;
}
