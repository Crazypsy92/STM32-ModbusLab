#include "modbus.h"
#include "modbus_rtt.h"

#include <string.h>

volatile MbStats g_mb_stats;

void MbStats_Reset(void) {
    memset((void *)&g_mb_stats, 0, sizeof(g_mb_stats));
    MbRtt_Reset(&g_mb_rtt);
}

int Mb_BaudValid(uint32_t baud) {
    switch (baud) {
        case 1200u:
        case 2400u:
        case 4800u:
        case 9600u:
        case 19200u:
        case 38400u:
        case 57600u:
        case 115200u:
            return 1;
        default:
            return 0;
    }
}

void Mb_TimingForBaud(uint32_t baud, uint32_t *t15_us, uint32_t *t35_us) {
    /* 8E1 = 11 bit times per character. Keep the switch-over at exactly
     * 19200: 19200 still uses 1.5/3.5 character times, 38400 and above use
     * the fixed minimum plus one character of receiver protection. */
    uint32_t char_us;
    uint32_t t15;
    uint32_t t35;

    if (baud == 0u)
        baud = 115200u;
    char_us = (11u * 1000000u + baud - 1u) / baud;
    if (baud > 19200u) {
        t15 = 750u + char_us;
        t35 = 1750u + char_us;
    } else {
        t15 = (15u * char_us + 9u) / 10u;
        t35 = (35u * char_us + 9u) / 10u;
    }
    if (t35 < 50u)
        t35 = 50u;
    if (t35 > 60000u)
        t35 = 60000u;
    if (t15 >= t35)
        t15 = t35 - 1u;
    if (t15_us != NULL)
        *t15_us = t15;
    if (t35_us != NULL)
        *t35_us = t35;
}

/* FC08 / no-response helpers keep the counter policy in one place. */
static void note_no_response(void) {
    g_mb_stats.no_response++;
}

static uint16_t be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static void put16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

uint16_t Mb_Crc16(const uint8_t *data, size_t size) {
    uint16_t crc = 0xffffu;
    while (size--) {
        crc ^= *data++;
        for (unsigned bit = 0; bit < 8u; ++bit)
            crc = (uint16_t)((crc >> 1) ^ ((crc & 1u) ? 0xa001u : 0u));
    }
    return crc;
}

size_t Mb_AduFinish(uint8_t *adu, size_t pdu_len) {
    if (adu == NULL || pdu_len < 2u || pdu_len > MB_RTU_MAX_ADU - 2u)
        return 0u;
    uint16_t crc = Mb_Crc16(adu, pdu_len);
    adu[pdu_len] = (uint8_t)crc; /* low byte first on the wire */
    adu[pdu_len + 1u] = (uint8_t)(crc >> 8);
    return pdu_len + 2u;
}

MbAduStatus Mb_AduParse(const uint8_t *adu, size_t len, MbAdu *out) {
    if (adu == NULL || out == NULL)
        return MB_ADU_TOO_SHORT;
    if (len < MB_RTU_MIN_ADU)
        return MB_ADU_TOO_SHORT;
    if (len > MB_RTU_MAX_ADU)
        return MB_ADU_TOO_LONG;
    uint16_t got = (uint16_t)((uint16_t)adu[len - 2u] | ((uint16_t)adu[len - 1u] << 8));
    if (Mb_Crc16(adu, len - 2u) != got)
        return MB_ADU_BAD_CRC;
    out->unit = adu[0];
    out->fc = adu[1];
    out->data = adu + 2;
    out->data_len = (uint16_t)(len - 4u);
    return MB_ADU_OK;
}

size_t Mb_AduException(uint8_t *adu, uint8_t unit, uint8_t fc, uint8_t ex) {
    if (adu == NULL)
        return 0u;
    adu[0] = unit;
    adu[1] = (uint8_t)(fc | 0x80u);
    adu[2] = ex;
    return Mb_AduFinish(adu, 3u);
}

/* ------------------------------------------------------------------------- */
/* Slave                                                                      */
/* ------------------------------------------------------------------------- */

void Mb_Init(MbDevice *d) {
    if (d == NULL)
        return;
    memset(d, 0, sizeof(*d));
    d->unit_id = (BSP_MODBUS_UNIT_ID >= 1u && BSP_MODBUS_UNIT_ID <= 247u)
                     ? (uint8_t)BSP_MODBUS_UNIT_ID
                     : (uint8_t)MB_UNIT_ID;
    d->holding[MB_HR_ENABLE] = 1u;
    d->holding[MB_HR_PERIOD] = 10u;
    d->holding[MB_HR_THRESHOLD] = 500u;
    d->holding[MB_HR_HEARTBEAT] = 100u;
    d->holding[MB_HR_STATUS_FW] = MB_HR_FW_VERSION;
#ifndef BSP_MODBUS_BAUD
#define BSP_MODBUS_BAUD 115200u
#endif
    d->cfg_baud = (uint32_t)BSP_MODBUS_BAUD;
    d->holding[MB_HR_CFG_BAUD] = MB_HR_BAUD_CODE(BSP_MODBUS_BAUD);
    d->holding[MB_HR_CFG_UNIT] = d->unit_id;
    d->cfg_state = MB_CFG_STATE_IDLE;
    d->cfg_cmd = MB_CFG_CMD_NONE;
}

void Mb_SetUnit(MbDevice *d, uint8_t unit) {
    if (d != NULL && unit >= 1u && unit <= 247u) {
        d->unit_id = unit;
        d->holding[MB_HR_CFG_UNIT] = unit;
    }
}

void Mb_SetFault(MbDevice *d, uint8_t fault) {
    if (d != NULL)
        d->fault = fault ? 1u : 0u;
}

void Mb_SetCounter(MbDevice *d, uint32_t value) {
    if (d != NULL)
        d->counter = value;
}

void Mb_SetCounterHook(MbDevice *d, uint32_t (*read)(void)) {
    if (d != NULL)
        d->counter_read = read;
}

static int hr_is_hole(uint16_t address) {
    return address >= MB_HR_HOLE_FIRST && address <= MB_HR_HOLE_LAST;
}

static int hr_readable(uint16_t address) {
    if (address <= MB_HR_COUNTER_LO)
        return 1; /* params + scratch + counter */
    if (hr_is_hole(address))
        return 0;
    if (address >= MB_HR_UNMAPPED_FIRST && address <= MB_HR_UNMAPPED_LAST)
        return 0; /* Stage 4 regression: HR16 is illegal */
    return address >= MB_HR_STATUS_FW && address <= MB_HR_READ_LAST;
}

static int hr_read_range_ok(uint16_t address, uint16_t count) {
    for (uint16_t j = 0u; j < count; ++j) {
        uint16_t a = (uint16_t)(address + j);
        if (a > MB_HR_READ_LAST || !hr_readable(a))
            return 0;
    }
    return 1;
}

static int hr_write_range_ok(uint16_t address, uint16_t count) {
    if (address > MB_HR_PARAM_LAST)
        return 0;
    return count <= (uint16_t)(MB_HR_PARAM_LAST - address + 1u);
}

static int value_ok(uint16_t address, uint16_t value) {
    switch (address) {
        case MB_HR_ENABLE:
            return value <= MB_HR_ENABLE_MAX;
        case MB_HR_PERIOD:
            return value >= MB_HR_PERIOD_MIN && value <= MB_HR_PERIOD_MAX;
        case MB_HR_THRESHOLD:
            return value <= MB_HR_THRESHOLD_MAX;
        case MB_HR_HEARTBEAT:
            return value >= MB_HR_HEARTBEAT_MIN && value <= MB_HR_HEARTBEAT_MAX;
        case MB_HR_SCRATCH_HI:
        case MB_HR_SCRATCH_LO:
            return 1; /* raw codec scratch, any bit pattern */
        default:
            return 0;
    }
}

static void hr_set(MbDevice *d, uint16_t address, uint16_t value) {
    if (address <= MB_HR_PARAM_LAST)
        d->holding[address] = value;
}

static uint32_t counter_value(MbDevice *d) {
    return d->counter_read != NULL ? d->counter_read() : d->counter;
}

static int in_range(uint16_t address, uint16_t count, uint16_t limit) {
    return address < limit && count <= (uint16_t)(limit - address);
}

static void coil_set(MbDevice *d, uint16_t address, unsigned value) {
    uint8_t bit = (uint8_t)(1u << address);
    if (value)
        d->coils |= bit;
    else
        d->coils = (uint8_t)(d->coils & (uint8_t)~bit);
}

static size_t finish_response(uint8_t *tx, size_t len) {
    size_t total = Mb_AduFinish(tx, len);
    if (total != 0u)
        g_mb_stats.responses++;
    else
        g_mb_stats.slave_tx_drops++;
    return total;
}

static void put32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)(value >> 24);
    p[1] = (uint8_t)(value >> 16);
    p[2] = (uint8_t)(value >> 8);
    p[3] = (uint8_t)value;
}

static uint16_t diag_counter(uint16_t sub) {
    switch (sub) {
        case MB_DIAG_BUS_MESSAGE_COUNT:
            return (uint16_t)g_mb_stats.frames_rx;
        case MB_DIAG_BUS_COMM_ERROR_COUNT:
            return (uint16_t)g_mb_stats.crc_errors;
        case MB_DIAG_BUS_EXCEPTION_COUNT:
            return (uint16_t)g_mb_stats.exception_replies;
        case MB_DIAG_SERVER_MESSAGE_COUNT:
            return (uint16_t)g_mb_stats.requests;
        case MB_DIAG_SERVER_NO_RESPONSE:
            return (uint16_t)g_mb_stats.no_response;
        default:
            return 0u;
    }
}

static void diag_clear(MbDevice *dev) {
    /* Clear the counters exposed through FC08. responses / uart_errors and the
     * lifetime diag_clears tally are deliberately kept so external tooling can
     * still account for the clear command itself. */
    g_mb_stats.frames_rx = 0u;
    g_mb_stats.crc_errors = 0u;
    g_mb_stats.frame_errors = 0u;
    g_mb_stats.ignored_frames = 0u;
    g_mb_stats.broadcast_writes = 0u;
    g_mb_stats.exception_replies = 0u;
    g_mb_stats.requests = 0u;
    g_mb_stats.no_response = 0u;
    g_mb_stats.errors = 0u;
    g_mb_stats.diag_clears++;
    if (dev != NULL)
        dev->holding[MB_HR_STATUS_LAST_EX] = 0u;
}

size_t Mb_Process(MbDevice *dev, const uint8_t *rx, size_t len, uint8_t tx[MB_RTU_MAX_ADU]) {
    MbAdu adu;
    MbAduStatus status;
    uint16_t address = 0u, count = 0u;
    uint8_t ex = MB_EX_NONE;
    size_t out = 0u;
    int write;
    uint32_t counter_snapshot = 0u;

    if (dev == NULL || rx == NULL || tx == NULL)
        return 0u;

    g_mb_stats.frames_rx++;
    status = Mb_AduParse(rx, len, &adu);
    if (status != MB_ADU_OK) {
        if (status == MB_ADU_BAD_CRC)
            g_mb_stats.crc_errors++;
        else
            g_mb_stats.frame_errors++;
        g_mb_stats.errors++;
        return 0u;
    }
    if (adu.unit != dev->unit_id && adu.unit != MB_BROADCAST_ID) {
        g_mb_stats.ignored_frames++;
        return 0u; /* other slave: strict silence */
    }

    g_mb_stats.requests++;
    write = adu.fc == MB_FC_WRITE_COIL || adu.fc == MB_FC_WRITE_REGISTER ||
            adu.fc == MB_FC_WRITE_COILS || adu.fc == MB_FC_WRITE_REGISTERS;

    /* Broadcast reads are not allowed and must stay silent. */
    if (adu.unit == MB_BROADCAST_ID && !write) {
        g_mb_stats.ignored_frames++;
        note_no_response();
        return 0u;
    }

    tx[0] = dev->unit_id;
    tx[1] = adu.fc;

    /* Refresh the read-only mirrors before dispatch. */
    dev->input[3] = (uint16_t)g_mb_stats.requests;
    dev->input[4] = (uint16_t)g_mb_stats.responses;
    dev->input[5] = (uint16_t)g_mb_stats.errors;
    dev->input[6] = dev->discrete;
    dev->input[7] = dev->coils;

    /* A latched device fault answers 04 to everything except the explicit
     * "clear fault" command, so the bus peer can always recover the slave. */
    int fault_clear_cmd = 0;
    if (adu.fc == MB_FC_WRITE_REGISTER && adu.data_len == 4u) {
        uint16_t ea = be16(adu.data);
        uint16_t ev = be16(adu.data + 2u);
        fault_clear_cmd = ea == MB_HR_CMD && ev == MB_HR_CMD_FAULT_CLEAR;
    }
    if (dev->fault && !fault_clear_cmd) {
        ex = MB_EX_DEVICE_FAILURE;
        goto done;
    }

    switch (adu.fc) {
        case MB_FC_READ_COILS:
        case MB_FC_READ_DISCRETE:
        case MB_FC_READ_HOLDING:
        case MB_FC_READ_INPUT: {
            if (adu.data_len != 4u) {
                ex = MB_EX_ILLEGAL_VALUE;
                break;
            }
            address = be16(adu.data);
            count = be16(adu.data + 2u);
            const uint16_t limit = adu.fc == MB_FC_READ_COILS      ? MB_COIL_COUNT
                                   : adu.fc == MB_FC_READ_DISCRETE ? MB_DI_COUNT
                                   : adu.fc == MB_FC_READ_HOLDING  ? MB_HOLDING_COUNT
                                                                   : MB_INPUT_COUNT;
            const uint16_t max_count = (adu.fc <= MB_FC_READ_DISCRETE) ? 2000u : 125u;
            if (count == 0u || count > max_count) {
                ex = MB_EX_ILLEGAL_VALUE;
                break;
            }
            if (adu.fc == MB_FC_READ_HOLDING) {
                if (!hr_read_range_ok(address, count)) {
                    ex = MB_EX_ILLEGAL_ADDRESS;
                    break;
                }
            } else if (!in_range(address, count, limit)) {
                ex = MB_EX_ILLEGAL_ADDRESS;
                break;
            }
            if (adu.fc <= MB_FC_READ_DISCRETE) {
                const uint8_t bits = adu.fc == MB_FC_READ_COILS ? dev->coils : dev->discrete;
                uint8_t bytes = (uint8_t)((count + 7u) / 8u);
                tx[2] = bytes;
                for (uint8_t i = 0u; i < bytes; ++i) {
                    uint8_t packed = 0u;
                    for (uint8_t bit = 0u; bit < 8u; ++bit) {
                        uint16_t index = (uint16_t)(i * 8u + bit);
                        if (index < count && ((bits >> (address + index)) & 1u) != 0u)
                            packed = (uint8_t)(packed | (uint8_t)(1u << bit));
                    }
                    tx[3u + i] = packed;
                }
                out = 3u + bytes;
            } else if (adu.fc == MB_FC_READ_HOLDING) {
                /* One counter snapshot per request, never one load per register:
                 * both HR6 and HR7 are produced from the same 32-bit value. */
                if (address <= MB_HR_COUNTER_LO &&
                    (uint16_t)(address + count - 1u) >= MB_HR_COUNTER_HI) {
                    counter_snapshot = counter_value(dev);
                    g_mb_stats.snapshot_reads++;
                }
                tx[2] = (uint8_t)(2u * count);
                for (uint16_t j = 0u; j < count; ++j) {
                    uint16_t a = (uint16_t)(address + j);
                    uint16_t v;
                    if (a == MB_HR_COUNTER_HI)
                        v = (uint16_t)(counter_snapshot >> 16);
                    else if (a == MB_HR_COUNTER_LO)
                        v = (uint16_t)counter_snapshot;
                    else if (a == MB_HR_CFG_BAUD)
                        v = MB_HR_BAUD_CODE(dev->cfg_baud);
                    else if (a == MB_HR_CFG_UNIT)
                        v = dev->unit_id;
                    else if (a == MB_HR_CFG_COMMIT || a == MB_HR_CFG_FACTORY)
                        v = 0u;
                    else if (a == MB_HR_STATUS_CFG_STATE)
                        v = dev->cfg_state;
                    else if (a == MB_HR_STATUS_CFG_ROLLBACKS)
                        v = dev->cfg_rollbacks;
                    else if (a == MB_HR_STATUS_CFG_COMMITS)
                        v = dev->cfg_commits;
                    else if (a == MB_HR_STATUS_RST_CAUSE)
                        v = dev->cfg_rst_cause;
                    else
                        v = dev->holding[a];
                    put16(tx + 3u + 2u * j, v);
                }
                out = 3u + 2u * count;
            } else {
                const uint16_t *regs = dev->input;
                tx[2] = (uint8_t)(2u * count);
                for (uint16_t j = 0u; j < count; ++j)
                    put16(tx + 3u + 2u * j, regs[address + j]);
                out = 3u + 2u * count;
            }
            break;
        }
        case MB_FC_WRITE_COIL:
        case MB_FC_WRITE_REGISTER:
            if (adu.data_len != 4u) {
                ex = MB_EX_ILLEGAL_VALUE;
                break;
            }
            address = be16(adu.data);
            count = be16(adu.data + 2u);
            if (adu.fc == MB_FC_WRITE_COIL) {
                if (address >= MB_COIL_COUNT) {
                    ex = MB_EX_ILLEGAL_ADDRESS;
                    break;
                }
                if (count != 0u && count != 0xff00u) {
                    ex = MB_EX_ILLEGAL_VALUE;
                    break;
                }
                coil_set(dev, address, count != 0u);
            } else if (address <= MB_HR_PARAM_LAST) {
                if (!value_ok(address, count)) {
                    ex = MB_EX_ILLEGAL_VALUE; /* old value stays untouched */
                    break;
                }
                hr_set(dev, address, count);
            } else if (address == MB_HR_CMD) {
                if (count == MB_HR_CMD_FAULT_SET)
                    Mb_SetFault(dev, 1u);
                else if (count == MB_HR_CMD_FAULT_CLEAR)
                    Mb_SetFault(dev, 0u);
                else if (count == MB_HR_CMD_HANG) {
                    if (adu.unit == MB_BROADCAST_ID) {
                        ex = MB_EX_ILLEGAL_VALUE; /* never hang a whole bus */
                        break;
                    }
                    dev->hang_request = 1u;
                } else {
                    ex = MB_EX_ILLEGAL_VALUE;
                    break;
                }
            } else if (adu.unit == MB_BROADCAST_ID && address >= MB_HR_CFG_BAUD &&
                       address <= MB_HR_CFG_FACTORY) {
                /* A blind broadcast could move every node to a new baud rate with
                 * no confirmation path. Safe-config writes are unicast only. */
                ex = MB_EX_ILLEGAL_ADDRESS;
                break;
            } else if (dev->cfg_busy && (address == MB_HR_CFG_BAUD || address == MB_HR_CFG_UNIT ||
                                         address == MB_HR_CFG_FACTORY)) {
                /* One parameter change is already pending or inside its trial
                 * window. A second request would overwrite the target and make
                 * the eventual rollback ambiguous, so answer the standard
                 * Slave Device Busy instead of an FC06 echo that never applies. */
                ex = MB_EX_SLAVE_BUSY;
                break;
            } else if (address == MB_HR_CFG_BAUD) {
                uint32_t baud = MB_HR_BAUD_FROM_CODE(count);
                if (!Mb_BaudValid(baud)) {
                    ex = MB_EX_ILLEGAL_VALUE;
                    break;
                }
                dev->holding[MB_HR_CFG_BAUD] = count;
                dev->cfg_cmd = MB_CFG_CMD_BAUD;
            } else if (address == MB_HR_CFG_UNIT) {
                if (count < 1u || count > 247u) {
                    ex = MB_EX_ILLEGAL_VALUE;
                    break;
                }
                dev->holding[MB_HR_CFG_UNIT] = count;
                dev->cfg_cmd = MB_CFG_CMD_UNIT;
            } else if (address == MB_HR_CFG_COMMIT) {
                if (count != MB_HR_CFG_COMMIT_MAGIC) {
                    ex = MB_EX_ILLEGAL_VALUE;
                    break;
                }
                dev->cfg_cmd = MB_CFG_CMD_COMMIT;
            } else if (address == MB_HR_CFG_FACTORY) {
                if (count != MB_HR_CFG_FACTORY_MAGIC) {
                    ex = MB_EX_ILLEGAL_VALUE;
                    break;
                }
                dev->cfg_cmd = MB_CFG_CMD_FACTORY;
            } else if (address >= MB_HR_STATUS_CFG_STATE && address <= MB_HR_STATUS_RST_CAUSE) {
                ex = MB_EX_ILLEGAL_ADDRESS; /* status block is read-only */
                break;
            } else {
                ex = MB_EX_ILLEGAL_ADDRESS; /* read-only / hole / out of map */
                break;
            }
            memcpy(tx + 2u, adu.data, 4u);
            out = 6u;
            break;
        case MB_FC_WRITE_COILS:
        case MB_FC_WRITE_REGISTERS: {
            if (adu.data_len < 5u) {
                ex = MB_EX_ILLEGAL_VALUE;
                break;
            }
            address = be16(adu.data);
            count = be16(adu.data + 2u);
            uint16_t bytes = (uint16_t)adu.data[4];
            const uint16_t max_count = adu.fc == MB_FC_WRITE_COILS ? 1968u : 123u;
            const uint16_t limit =
                adu.fc == MB_FC_WRITE_COILS ? MB_COIL_COUNT : MB_HR_PARAM_LAST + 1u;
            const uint16_t need = adu.fc == MB_FC_WRITE_COILS ? (uint16_t)((count + 7u) / 8u)
                                                              : (uint16_t)(2u * count);
            if (count == 0u || count > max_count || bytes != need ||
                adu.data_len != (uint16_t)(5u + need)) {
                ex = MB_EX_ILLEGAL_VALUE;
                break;
            }
            if (adu.fc == MB_FC_WRITE_COILS) {
                if (!in_range(address, count, limit)) {
                    ex = MB_EX_ILLEGAL_ADDRESS;
                    break;
                }
            } else if (!hr_write_range_ok(address, count)) {
                /* Params only: a span that touches a RO slot or the hole is 02. */
                ex = MB_EX_ILLEGAL_ADDRESS;
                break;
            }
            if (adu.fc == MB_FC_WRITE_REGISTERS) {
                /* Validate every value before committing any of them. */
                for (uint16_t j = 0u; j < count; ++j) {
                    if (!value_ok((uint16_t)(address + j), be16(adu.data + 5u + 2u * j))) {
                        ex = MB_EX_ILLEGAL_VALUE;
                        goto done;
                    }
                }
                for (uint16_t j = 0u; j < count; ++j)
                    hr_set(dev, (uint16_t)(address + j), be16(adu.data + 5u + 2u * j));
            } else {
                for (uint16_t j = 0u; j < count; ++j) {
                    uint8_t packed = adu.data[5u + j / 8u];
                    coil_set(dev, (uint16_t)(address + j), (packed >> (j % 8u)) & 1u);
                }
            }
            memcpy(tx + 2u, adu.data, 4u);
            out = 6u;
            break;
        }
        case MB_FC_DIAGNOSTICS: {
            if (adu.data_len < 2u) {
                ex = MB_EX_ILLEGAL_VALUE;
                break;
            }
            uint16_t sub = be16(adu.data);
            if (sub == MB_DIAG_RETURN_QUERY) {
                /* Echo the complete sub-function + query data payload. */
                memcpy(tx + 2u, adu.data, adu.data_len);
                out = (size_t)adu.data_len + 2u;
            } else if (sub == MB_DIAG_CLEAR_COUNTERS) {
                if (adu.data_len != 2u) {
                    ex = MB_EX_ILLEGAL_VALUE;
                    break;
                }
                diag_clear(dev);
                put16(tx + 2u, sub);
                out = 4u;
            } else if (sub >= MB_DIAG_BUS_MESSAGE_COUNT && sub <= MB_DIAG_SERVER_NO_RESPONSE) {
                if (adu.data_len != 2u) {
                    ex = MB_EX_ILLEGAL_VALUE;
                    break;
                }
                put16(tx + 2u, sub);
                put16(tx + 4u, diag_counter(sub));
                out = 6u;
            } else if (sub == MB_DIAG_LAB_SNAPSHOT) {
                if (adu.data_len != 2u) {
                    ex = MB_EX_ILLEGAL_VALUE;
                    break;
                }
                put16(tx + 2u, sub);
                put32(tx + 4u, g_mb_stats.frames_rx);
                put32(tx + 8u, g_mb_stats.crc_errors);
                put32(tx + 12u, g_mb_stats.exception_replies);
                put32(tx + 16u, g_mb_stats.requests);
                put32(tx + 20u, g_mb_stats.no_response);
                put32(tx + 24u, g_mb_stats.ignored_frames);
                put32(tx + 28u, g_mb_stats.broadcast_writes);
                out = 4u + 4u * MB_DIAG_LAB_WORDS;
            } else {
                ex = MB_EX_ILLEGAL_FUNCTION;
            }
            break;
        }
        default:
            ex = MB_EX_ILLEGAL_FUNCTION;
            break;
    }

done:
    if (ex != MB_EX_NONE) {
        g_mb_stats.errors++;
        dev->holding[MB_HR_STATUS_LAST_EX] = ex;
        if (adu.unit == MB_BROADCAST_ID) {
            note_no_response();
            return 0u; /* broadcast never answers, even on error */
        }
        g_mb_stats.exception_replies++;
        out = Mb_AduException(tx, dev->unit_id, adu.fc, ex);
        if (out != 0u)
            g_mb_stats.responses++;
        return out;
    }

    if (write) {
        ++dev->holding[MB_HR_STATUS_WRITES];
        dev->input[7] = dev->coils;
    }
    if (adu.unit == MB_BROADCAST_ID) {
        g_mb_stats.broadcast_writes++;
        note_no_response();
        return 0u; /* executed, strictly zero reply */
    }
    return finish_response(tx, out);
}
