#include "modbus.h"
#include "modbus_codec.h"
#include "modbus_router.h"
#include "modbus_sched.h"
#include "modbus_param.h"
#include "modbus_rtt.h"

/* Single-source point table. MB_REGMAP_CHECK pins every generated address
 * macro against modbus.h; MB_REGMAP_EMIT_TABLE exposes the map so the test can
 * also verify the documented access rules against the real parser. */
#define MB_REGMAP_CHECK 1
#define MB_REGMAP_EMIT_TABLE 1
#include "modbus_regmap_gen.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);           \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

/* Frozen statistics prefix: existing tools read requests/responses/errors by
 * offset. New counters must only be appended after these three fields. */
_Static_assert(offsetof(MbStats, requests) == 0, "requests must stay first");
_Static_assert(offsetof(MbStats, responses) == 4, "responses offset changed");
_Static_assert(offsetof(MbStats, errors) == 8, "errors offset changed");
_Static_assert(offsetof(MbStats, frames_rx) > offsetof(MbStats, errors),
               "new stats must be appended");
/* USART2 PA2/PA3 port counters are the newest tail fields; keep their offsets
 * stable for SWD sampling tools. Tail growth must happen here, never by
 * inserting fields earlier in the struct. */
_Static_assert(offsetof(MbStats, master_tx_errors) == 76,
               "master_tx_errors offset changed");
_Static_assert(offsetof(MbStats, port_tx_frames) == 80,
               "port_tx_frames must follow master_tx_errors");
_Static_assert(offsetof(MbStats, t15_violations) == 84,
               "t15_violations offset changed");
/* Stage 4 tail fields: 32-bit snapshot and byte-order counters. */
_Static_assert(offsetof(MbStats, snapshot_reads) == 88,
               "snapshot_reads must follow t15_violations");
_Static_assert(offsetof(MbStats, counter_reads) == 92,
               "counter_reads offset changed");
_Static_assert(offsetof(MbStats, torn_reads) == 96,
               "torn_reads offset changed");
_Static_assert(offsetof(MbStats, counter_crossings) == 100,
               "counter_crossings offset changed");
_Static_assert(offsetof(MbStats, codec_roundtrips) == 104,
               "codec_roundtrips offset changed");
_Static_assert(offsetof(MbStats, codec_errors) == 108,
               "codec_errors offset changed");
/* Stage 5 scheduler tail fields: appended only, never inserted. */
_Static_assert(offsetof(MbStats, sched_polls_ok) == 112,
               "sched_polls_ok must follow codec_errors");
_Static_assert(offsetof(MbStats, sched_polls_fail) == 116,
               "sched_polls_fail offset changed");
_Static_assert(offsetof(MbStats, sched_writes_ok) == 120,
               "sched_writes_ok offset changed");
_Static_assert(offsetof(MbStats, sched_writes_fail) == 124,
               "sched_writes_fail offset changed");
_Static_assert(offsetof(MbStats, sched_write_bypass) == 128,
               "sched_write_bypass offset changed");
_Static_assert(offsetof(MbStats, sched_write_latency_last_ms) == 132,
               "sched_write_latency_last_ms offset changed");
_Static_assert(offsetof(MbStats, sched_write_latency_max_ms) == 136,
               "sched_write_latency_max_ms offset changed");
_Static_assert(offsetof(MbStats, sched_write_latency_total_ms) == 140,
               "sched_write_latency_total_ms offset changed");
_Static_assert(offsetof(MbStats, sched_offline_events) == 144,
               "sched_offline_events offset changed");
_Static_assert(offsetof(MbStats, sched_probe_attempts) == 148,
               "sched_probe_attempts offset changed");
_Static_assert(offsetof(MbStats, sched_probe_ok) == 152,
               "sched_probe_ok offset changed");
_Static_assert(offsetof(MbStats, sched_probe_fail) == 156,
               "sched_probe_fail offset changed");
_Static_assert(offsetof(MbStats, sched_restores) == 160,
               "sched_restores offset changed");
_Static_assert(offsetof(MbStats, sched_bad_crc) == 164,
               "sched_bad_crc offset changed");
_Static_assert(offsetof(MbStats, sched_bad_unit) == 168,
               "sched_bad_unit offset changed");
_Static_assert(offsetof(MbStats, sched_queue_drops) == 172,
               "sched_queue_drops offset changed");
/* Stage 6 / V1.0 tail fields: appended only, never inserted. */
_Static_assert(offsetof(MbStats, diag_clears) == 176,
               "diag_clears must follow sched_queue_drops");
_Static_assert(offsetof(MbStats, no_response) == 180,
               "no_response offset changed");
_Static_assert(offsetof(MbStats, cfg_requests) == 184,
               "cfg_requests offset changed");
_Static_assert(offsetof(MbStats, cfg_commits) == 188,
               "cfg_commits offset changed");
_Static_assert(offsetof(MbStats, cfg_rollbacks) == 192,
               "cfg_rollbacks offset changed");
_Static_assert(offsetof(MbStats, cfg_timeouts) == 196,
               "cfg_timeouts offset changed");
_Static_assert(offsetof(MbStats, cfg_persist_errors) == 200,
               "cfg_persist_errors offset changed");
_Static_assert(offsetof(MbStats, cfg_loaded) == 204,
               "cfg_loaded offset changed");
_Static_assert(offsetof(MbStats, rtt_samples) == 208,
               "rtt_samples offset changed");
_Static_assert(offsetof(MbStats, rtt_min_us) == 212,
               "rtt_min_us offset changed");
_Static_assert(offsetof(MbStats, rtt_max_us) == 216,
               "rtt_max_us offset changed");
_Static_assert(offsetof(MbStats, rtt_p50_us) == 220,
               "rtt_p50_us offset changed");
_Static_assert(offsetof(MbStats, rtt_p99_us) == 224,
               "rtt_p99_us offset changed");
_Static_assert(offsetof(MbStats, rtt_hist_overflow) == 228,
               "rtt_hist_overflow offset changed");
_Static_assert(offsetof(MbStats, rst_iwdg) == 232,
               "rst_iwdg offset changed");
_Static_assert(offsetof(MbStats, rst_por) == 236,
               "rst_por offset changed");
_Static_assert(offsetof(MbStats, rst_pin) == 240,
               "rst_pin offset changed");
_Static_assert(offsetof(MbStats, rst_sw) == 244,
               "rst_sw offset changed");
_Static_assert(offsetof(MbStats, rst_csr) == 248,
               "rst_csr offset changed");
_Static_assert(offsetof(MbStats, rst_iwdg_total) == 252,
               "rst_iwdg_total offset changed");
_Static_assert(offsetof(MbStats, hang_injections) == 256,
               "hang_injections offset changed");
_Static_assert(offsetof(MbStats, wdg_nominal_ms) == 260,
               "wdg_nominal_ms offset changed");
_Static_assert(sizeof(MbStats) == 264, "MbStats size changed unexpectedly");

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static size_t make_adu(uint8_t *adu, uint8_t unit, uint8_t fc,
                       const uint8_t *data, size_t data_len)
{
    adu[0] = unit;
    adu[1] = fc;
    if (data_len != 0u)
        memcpy(adu + 2u, data, data_len);
    return Mb_AduFinish(adu, data_len + 2u);
}

static size_t make_read(uint8_t *adu, uint8_t unit, uint8_t fc,
                        uint16_t addr, uint16_t qty)
{
    uint8_t data[4];
    put16(data, addr);
    put16(data + 2, qty);
    return make_adu(adu, unit, fc, data, sizeof(data));
}

static size_t make_write16(uint8_t *adu, uint8_t unit, uint8_t fc,
                           uint16_t addr, uint16_t value)
{
    uint8_t data[4];
    put16(data, addr);
    put16(data + 2, value);
    return make_adu(adu, unit, fc, data, sizeof(data));
}

static size_t make_write_multi(uint8_t *adu, uint8_t unit, uint8_t fc,
                               uint16_t addr, uint16_t qty, uint8_t bytes,
                               const uint8_t *values)
{
    uint8_t data[5 + 246];
    put16(data, addr);
    put16(data + 2, qty);
    data[4] = bytes;
    memcpy(data + 5, values, bytes);
    return make_adu(adu, unit, fc, data, (size_t)5u + bytes);
}

static void check_crc(const uint8_t *adu, size_t len)
{
    CHECK(len >= 4u);
    CHECK(Mb_Crc16(adu, len) == 0u);
}

static void expect_response(const char *name, uint8_t *tx, size_t got,
                            const uint8_t *expected, size_t expected_len)
{
    if (got != expected_len) {
        printf("FAIL %s: length %zu != %zu\n", name, got, expected_len);
        ++failures;
        return;
    }
    check_crc(tx, got);
    if (memcmp(tx, expected, expected_len) != 0) {
        printf("FAIL %s: payload mismatch\n", name);
        ++failures;
    }
}

static void test_crc_and_adu(void)
{
    CHECK(Mb_Crc16((const uint8_t *)"123456789", 9) == 0x4b37u);

    uint8_t adu[MB_RTU_MAX_ADU];
    size_t len = make_read(adu, 1u, MB_FC_READ_HOLDING, 0u, 1u);
    CHECK(len == 8u);
    const uint8_t expected[8] = {0x01, 0x03, 0x00, 0x00,
                                 0x00, 0x01, 0x84, 0x0a};
    CHECK(memcmp(adu, expected, sizeof(expected)) == 0);

    MbAdu parsed;
    CHECK(Mb_AduParse(adu, len, &parsed) == MB_ADU_OK);
    CHECK(parsed.unit == 1u && parsed.fc == 0x03u && parsed.data_len == 4u);

    CHECK(Mb_AduParse(adu, 3u, &parsed) == MB_ADU_TOO_SHORT);
    CHECK(Mb_AduParse(adu, 257u, &parsed) == MB_ADU_TOO_LONG);

    uint8_t bad[8];
    memcpy(bad, adu, sizeof(bad));
    bad[7] ^= 0x01u;
    CHECK(Mb_AduParse(bad, sizeof(bad), &parsed) == MB_ADU_BAD_CRC);

    /* 256-byte ADU boundary is accepted by the codec. */
    uint8_t max[MB_RTU_MAX_ADU];
    memset(max, 0x5a, sizeof(max));
    max[0] = 1u;
    max[1] = 0x10u;
    size_t max_len = Mb_AduFinish(max, MB_RTU_MAX_ADU - 2u);
    CHECK(max_len == MB_RTU_MAX_ADU);
    CHECK(Mb_AduParse(max, max_len, &parsed) == MB_ADU_OK);
    CHECK(Mb_AduFinish(max, MB_RTU_MAX_ADU - 1u) == 0u);

    uint8_t ex[8];
    size_t ex_len = Mb_AduException(ex, 1u, 0x03u, MB_EX_ILLEGAL_VALUE);
    CHECK(ex_len == 5u);
    CHECK(ex[0] == 1u && ex[1] == 0x83u && ex[2] == 0x03u);
    check_crc(ex, ex_len);
}

static void test_slave_functions(void)
{
    MbDevice d;
    uint8_t req[MB_RTU_MAX_ADU], tx[MB_RTU_MAX_ADU];
    MbStats_Reset();
    Mb_Init(&d);

    /* Known standard FC03 vector: HR0..1 = 1,10. */
    size_t n = make_read(req, 1u, MB_FC_READ_HOLDING, 0u, 2u);
    size_t got = Mb_Process(&d, req, n, tx);
    const uint8_t exp03[9] = {0x01, 0x03, 0x04, 0x00, 0x01,
                              0x00, 0x0a, 0x2b, 0xf4};
    expect_response("FC03 vector", tx, got, exp03, sizeof(exp03));
    CHECK(g_mb_stats.requests == 1u && g_mb_stats.responses == 1u);

    /* FC01 coils, FC02 discrete inputs. */
    d.coils = 0xa5u;
    n = make_read(req, 1u, MB_FC_READ_COILS, 0u, 8u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 6u && tx[2] == 1u && tx[3] == 0xa5u);
    check_crc(tx, got);

    d.discrete = 0x05u;
    n = make_read(req, 1u, MB_FC_READ_DISCRETE, 0u, 4u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 6u && tx[2] == 1u && tx[3] == 0x05u);
    check_crc(tx, got);

    /* FC04 input registers. */
    d.input[0] = 0x1234u;
    d.input[1] = 0x5678u;
    n = make_read(req, 1u, MB_FC_READ_INPUT, 0u, 2u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 9u && tx[2] == 4u && tx[3] == 0x12u && tx[4] == 0x34u &&
          tx[5] == 0x56u && tx[6] == 0x78u);
    check_crc(tx, got);

    /* FC05 write single coil, echo response. */
    n = make_write16(req, 1u, MB_FC_WRITE_COIL, 2u, 0xff00u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && (d.coils & 0x04u) != 0u);
    CHECK(memcmp(tx, req, 8u) == 0);
    n = make_write16(req, 1u, MB_FC_WRITE_COIL, 2u, 0x0000u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && (d.coils & 0x04u) == 0u);

    /* FC06 write single holding register / FC03 readback. */
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, 1u, 321u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && d.holding[1] == 321u);
    n = make_read(req, 1u, MB_FC_READ_HOLDING, 1u, 1u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 7u && tx[3] == 0x01u && tx[4] == 0x41u);

    /* FC0F write multiple coils. */
    const uint8_t coil_pattern[1] = {0x5au};
    n = make_write_multi(req, 1u, MB_FC_WRITE_COILS, 0u, 8u, 1u,
                         coil_pattern);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && d.coils == 0x5au);
    CHECK(tx[2] == 0u && tx[3] == 0u && tx[4] == 0u && tx[5] == 8u);

    /* FC10 write multiple holding registers, prevalidation then commit. */
    const uint8_t regs[4] = {0x00, 0x02, 0x00, 0x19};
    n = make_write_multi(req, 1u, MB_FC_WRITE_REGISTERS, 0u, 2u, 4u, regs);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && d.holding[0] == 2u && d.holding[1] == 25u);
    CHECK(g_mb_stats.broadcast_writes == 0u);
}

static void test_exceptions(void)
{
    MbDevice d;
    uint8_t req[MB_RTU_MAX_ADU], tx[MB_RTU_MAX_ADU];
    MbStats_Reset();
    Mb_Init(&d);

    struct {
        const char *name;
        uint8_t unit;
        uint8_t fc;
        uint8_t data[8];
        size_t data_len;
        uint8_t code;
    } cases[] = {
        {"illegal function", 1u, 0x41u, {0}, 0u, MB_EX_ILLEGAL_FUNCTION},
        {"address", 1u, MB_FC_READ_HOLDING, {0, 8, 0, 1}, 4u,
         MB_EX_ILLEGAL_ADDRESS},
        {"zero qty", 1u, MB_FC_READ_HOLDING, {0, 0, 0, 0}, 4u,
         MB_EX_ILLEGAL_VALUE},
        {"coil value", 1u, MB_FC_WRITE_COIL, {0, 0, 0x12, 0x34}, 4u,
         MB_EX_ILLEGAL_VALUE},
        {"register value", 1u, MB_FC_WRITE_REGISTER, {0, 0, 0, 3}, 4u,
         MB_EX_ILLEGAL_VALUE},
        {"short data", 1u, MB_FC_READ_HOLDING, {0, 0}, 2u,
         MB_EX_ILLEGAL_VALUE},
    };

    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        size_t n = make_adu(req, cases[i].unit, cases[i].fc, cases[i].data,
                            cases[i].data_len);
        size_t got = Mb_Process(&d, req, n, tx);
        if (got != 5u || tx[1] != (uint8_t)(cases[i].fc | 0x80u) ||
            tx[2] != cases[i].code) {
            printf("FAIL exception case %s\n", cases[i].name);
            ++failures;
        }
        check_crc(tx, got);
    }

    /* Multi-write must not partially commit: HR0 valid, HR1 invalid. */
    uint16_t before0 = d.holding[0], before1 = d.holding[1];
    const uint8_t bad_regs[4] = {0x00, 0x00, 0x00, 0x00};
    size_t n = make_write_multi(req, 1u, MB_FC_WRITE_REGISTERS, 0u, 2u, 4u,
                                bad_regs);
    size_t got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_VALUE);
    CHECK(d.holding[0] == before0 && d.holding[1] == before1);

    /* Device failure fault injection. */
    Mb_SetFault(&d, 1u);
    n = make_read(req, 1u, MB_FC_READ_HOLDING, 0u, 1u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_DEVICE_FAILURE);
    Mb_SetFault(&d, 0u);

    CHECK(g_mb_stats.exception_replies >= 7u);
    CHECK(g_mb_stats.errors >= 7u);
}

static void test_broadcast_and_filters(void)
{
    MbDevice d;
    uint8_t req[MB_RTU_MAX_ADU], tx[MB_RTU_MAX_ADU];
    MbStats_Reset();
    Mb_Init(&d);

    /* Broadcast write executes, zero reply. */
    uint16_t responses_before = g_mb_stats.responses;
    size_t n = make_write16(req, 0u, MB_FC_WRITE_REGISTER, 1u, 42u);
    size_t got = Mb_Process(&d, req, n, tx);
    CHECK(got == 0u && d.holding[1] == 42u);
    CHECK(g_mb_stats.responses == responses_before);
    CHECK(g_mb_stats.broadcast_writes == 1u);

    /* Broadcast coil write executes. */
    n = make_write16(req, 0u, MB_FC_WRITE_COIL, 0u, 0xff00u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 0u && (d.coils & 1u) != 0u);
    CHECK(g_mb_stats.broadcast_writes == 2u);

    /* Broadcast read stays silent and does not count as a write. */
    n = make_read(req, 0u, MB_FC_READ_HOLDING, 0u, 1u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 0u && g_mb_stats.broadcast_writes == 2u);

    /* Other unit id: silence, no map change. */
    uint16_t hr1 = d.holding[1];
    n = make_write16(req, 2u, MB_FC_WRITE_REGISTER, 1u, 77u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 0u && d.holding[1] == hr1);
    CHECK(g_mb_stats.ignored_frames >= 2u);

    /* Bad CRC: silence, counted. */
    n = make_read(req, 1u, MB_FC_READ_HOLDING, 0u, 1u);
    req[n - 1u] ^= 0x01u;
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 0u && g_mb_stats.crc_errors == 1u);

    /* Truncated frame (below the 4-byte ADU minimum). */
    n = make_read(req, 1u, MB_FC_READ_HOLDING, 0u, 1u);
    got = Mb_Process(&d, req, 3u, tx);
    CHECK(got == 0u && g_mb_stats.frame_errors >= 1u);

    /* Oversize frame. */
    uint8_t big[257];
    memset(big, 0, sizeof(big));
    got = Mb_Process(&d, big, sizeof(big), tx);
    CHECK(got == 0u && g_mb_stats.frame_errors >= 2u);

    /* Minimum 4-byte ADU with an unknown FC gets a normal exception reply. */
    uint8_t min[4] = {1u, 0x41u, 0u, 0u};
    size_t min_len = Mb_AduFinish(min, 2u);
    got = Mb_Process(&d, min, min_len, tx);
    CHECK(got == 5u && tx[1] == 0xc1u && tx[2] == MB_EX_ILLEGAL_FUNCTION);

    /* 255-byte valid FC16 frame reaches the map check -> exception 02. */
    uint8_t values[246];
    memset(values, 0, sizeof(values));
    n = make_write_multi(req, 1u, MB_FC_WRITE_REGISTERS, 0u, 123u, 246u,
                         values);
    CHECK(n == 255u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_ADDRESS);

    /* 256-byte CRC-valid frame has an impossible FC16 length -> exception 03. */
    uint8_t frame256[MB_RTU_MAX_ADU];
    memset(frame256, 0, sizeof(frame256));
    frame256[0] = 1u;
    frame256[1] = MB_FC_WRITE_REGISTERS;
    frame256[2] = 0u;
    frame256[3] = 0u;
    frame256[4] = 0u;
    frame256[5] = 123u;
    frame256[6] = 246u;
    size_t len256 = Mb_AduFinish(frame256, MB_RTU_MAX_ADU - 2u);
    CHECK(len256 == MB_RTU_MAX_ADU);
    got = Mb_Process(&d, frame256, len256, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_VALUE);

    /* The absolute 256-byte ADU maximum is accepted and dispatched. */
    uint8_t max_unknown[MB_RTU_MAX_ADU];
    memset(max_unknown, 0xa5, sizeof(max_unknown));
    max_unknown[0] = 1u;
    max_unknown[1] = 0x41u;
    size_t max_unknown_len = Mb_AduFinish(max_unknown, MB_RTU_MAX_ADU - 2u);
    CHECK(max_unknown_len == MB_RTU_MAX_ADU);
    got = Mb_Process(&d, max_unknown, max_unknown_len, tx);
    CHECK(got == 5u && tx[1] == 0xc1u && tx[2] == MB_EX_ILLEGAL_FUNCTION);
}

/* ------------------------------------------------------------------------- */
/* Master engine with a deterministic fake bus                                */
/* ------------------------------------------------------------------------- */
typedef struct {
    MbDevice slave;
    uint8_t req[MB_RTU_MAX_ADU];
    uint8_t rsp[MB_RTU_MAX_ADU];
    uint16_t req_len;
    uint16_t rsp_len;
    const uint8_t *forced;
    size_t forced_len;
    int silent;
    int send_fail;
    int delivered;
    uint32_t now;
} FakeBus;

static int fake_send(void *ctx, const uint8_t *adu, size_t len)
{
    FakeBus *bus = (FakeBus *)ctx;
    if (bus->send_fail)
        return -1;
    if (len > sizeof(bus->req))
        return -1;
    memcpy(bus->req, adu, len);
    bus->req_len = (uint16_t)len;
    bus->delivered = 0;
    bus->rsp_len = 0u;
    if (!bus->silent && bus->forced == NULL)
        bus->rsp_len = (uint16_t)Mb_Process(&bus->slave, bus->req,
                                            bus->req_len, bus->rsp);
    return 0;
}

static int fake_tx_busy(void *ctx)
{
    (void)ctx;
    return 0;
}

static size_t fake_recv(void *ctx, uint8_t *buf, size_t cap)
{
    FakeBus *bus = (FakeBus *)ctx;
    if (bus->delivered)
        return 0u;
    bus->delivered = 1;
    if (bus->silent)
        return 0u;
    if (bus->forced != NULL) {
        if (bus->forced_len > cap)
            return 0u;
        memcpy(buf, bus->forced, bus->forced_len);
        return bus->forced_len;
    }
    if (bus->rsp_len == 0u || bus->rsp_len > cap)
        return 0u;
    memcpy(buf, bus->rsp, bus->rsp_len);
    return bus->rsp_len;
}

static uint32_t fake_now(void *ctx)
{
    return ((FakeBus *)ctx)->now;
}

static uint32_t fake_now_us(void *ctx)
{
    /* 1000 us per simulated millisecond; RTT then spans the configured step. */
    return ((FakeBus *)ctx)->now * 1000u;
}

static const MbTransport fake_transport = {
    fake_send, fake_tx_busy, fake_recv, fake_now, fake_now_us
};

static void fake_init(FakeBus *bus)
{
    memset(bus, 0, sizeof(*bus));
    Mb_Init(&bus->slave);
}

static int run_master(MbMaster *m, FakeBus *bus, uint32_t step_ms)
{
    for (int i = 0; i < 20; ++i) {
        if (MbMaster_Poll(m, &fake_transport, bus))
            return 1;
        bus->now += step_ms;
    }
    return 0;
}

static void test_master(void)
{
    MbMaster m;
    FakeBus bus;
    MbStats_Reset();
    fake_init(&bus);
    MbMaster_Init(&m);
    MbMaster_SetTimeout(&m, 100u);

    /* Normal FC03 read. */
    CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_HOLDING, 0u, 2u) == 1);
    CHECK(MbMaster_Busy(&m) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_OK);
    CHECK(MbMaster_DataLen(&m) == 4u);
    CHECK(MbMaster_Data(&m)[0] == 0u && MbMaster_Data(&m)[1] == 1u);
    CHECK(MbMaster_Data(&m)[2] == 0u && MbMaster_Data(&m)[3] == 10u);
    CHECK(g_mb_stats.master_requests == 1u && g_mb_stats.master_ok == 1u);

    /* FC02 discrete inputs and FC04 input registers through the master. */
    bus.slave.discrete = 0x0au;
    CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_DISCRETE, 0u, 4u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_OK);
    CHECK(MbMaster_DataLen(&m) == 1u &&
          (MbMaster_Data(&m)[0] & 0x0fu) == 0x0au);
    bus.slave.input[0] = 0x1234u;
    CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_INPUT, 0u, 1u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_OK);
    CHECK(MbMaster_DataLen(&m) == 2u && MbMaster_Data(&m)[0] == 0x12u &&
          MbMaster_Data(&m)[1] == 0x34u);

    /* Write register then read it back. */
    CHECK(MbMaster_WriteRegister(&m, 1u, 1u, 20u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_OK && bus.slave.holding[1] == 20u);
    CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_HOLDING, 1u, 1u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_OK);
    CHECK(MbMaster_DataLen(&m) == 2u && MbMaster_Data(&m)[1] == 20u);

    /* Exception 02. */
    CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_HOLDING, 8u, 1u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_EXCEPTION);
    CHECK(MbMaster_ExceptionCode(&m) == MB_EX_ILLEGAL_ADDRESS);

    /* Exception 04 via slave fault. */
    Mb_SetFault(&bus.slave, 1u);
    CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_HOLDING, 0u, 1u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_EXCEPTION);
    CHECK(MbMaster_ExceptionCode(&m) == MB_EX_DEVICE_FAILURE);
    Mb_SetFault(&bus.slave, 0u);

    /* Multi-coil and multi-register writes. */
    const uint8_t packed = 0x3cu;
    CHECK(MbMaster_WriteCoils(&m, 1u, 0u, 8u, &packed) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_OK && bus.slave.coils == 0x3cu);
    CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_COILS, 0u, 8u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_OK);
    CHECK(MbMaster_DataLen(&m) == 1u && MbMaster_Data(&m)[0] == 0x3cu);
    CHECK(MbMaster_WriteCoil(&m, 1u, 0u, 1) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_OK);
    CHECK((bus.slave.coils & 1u) == 1u);
    const uint16_t regs[2] = {2u, 25u};
    CHECK(MbMaster_WriteRegisters(&m, 1u, 0u, 2u, regs) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_OK && bus.slave.holding[0] == 2u &&
          bus.slave.holding[1] == 25u);

    /* Broadcast: executes, no response, completes after TX. */
    uint32_t before = g_mb_stats.master_broadcasts;
    CHECK(MbMaster_WriteRegister(&m, 0u, 1u, 42u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_OK);
    CHECK(bus.slave.holding[1] == 42u);
    CHECK(m.rsp_len == 0u);
    CHECK(g_mb_stats.master_broadcasts == before + 1u);

    /* Non-blocking timeout: no time advance means still waiting. */
    bus.silent = 1;
    CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_HOLDING, 0u, 1u) == 1);
    CHECK(MbMaster_Poll(&m, &fake_transport, &bus) == 0);  /* send */
    CHECK(MbMaster_Poll(&m, &fake_transport, &bus) == 0);  /* wait, no time */
    CHECK(MbMaster_Busy(&m) == 1);
    bus.now += 99u;
    CHECK(MbMaster_Poll(&m, &fake_transport, &bus) == 0);
    bus.now += 1u;
    CHECK(MbMaster_Poll(&m, &fake_transport, &bus) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_TIMEOUT);
    bus.silent = 0;

    /* Bad CRC response. */
    uint8_t req[MB_RTU_MAX_ADU], good[MB_RTU_MAX_ADU];
    size_t n = make_read(req, 1u, MB_FC_READ_HOLDING, 0u, 1u);
    (void)n;
    size_t good_len = make_read(good, 1u, MB_FC_READ_HOLDING, 0u, 1u);
    /* Build a valid response by hand, then corrupt its CRC. */
    (void)good_len;
    const uint8_t resp[7] = {0x01, 0x03, 0x02, 0x00, 0x01, 0x79, 0x84};
    memcpy(good, resp, sizeof(resp));
    good[sizeof(resp) - 1u] ^= 0x01u;
    bus.forced = good;
    bus.forced_len = sizeof(resp);
    bus.delivered = 0;
    CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_HOLDING, 0u, 1u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_CRC);

    /* Wrong unit in the response (valid CRC for unit 2). */
    uint8_t wrong_unit[7] = {0x02, 0x03, 0x02, 0x00, 0x01, 0x00, 0x00};
    size_t wu_len = Mb_AduFinish(wrong_unit, 5u);
    bus.forced = wrong_unit;
    bus.forced_len = wu_len;
    bus.delivered = 0;
    CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_HOLDING, 0u, 1u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_UNIT);

    /* Wrong function code in the response. */
    uint8_t wrong_fc[7] = {0x01, 0x04, 0x02, 0x00, 0x01, 0x00, 0x00};
    size_t wf_len = Mb_AduFinish(wrong_fc, 5u);
    bus.forced = wrong_fc;
    bus.forced_len = wf_len;
    bus.delivered = 0;
    CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_HOLDING, 0u, 1u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_FC);

    /* Malformed byte count. */
    uint8_t short_rsp[6] = {0x01, 0x03, 0x04, 0x00, 0x01, 0x00};
    size_t sr_len = Mb_AduFinish(short_rsp, 4u);
    bus.forced = short_rsp;
    bus.forced_len = sr_len;
    bus.delivered = 0;
    CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_HOLDING, 0u, 2u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_FRAME);
    bus.forced = NULL;
    bus.forced_len = 0u;

    /* Transport send failure. */
    bus.send_fail = 1;
    CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_HOLDING, 0u, 1u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_TX);
    bus.send_fail = 0;

    /* 100 consecutive transactions. */
    for (int i = 0; i < 100; ++i) {
        CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_HOLDING, 0u, 2u) == 1);
        CHECK(run_master(&m, &bus, 1u) == 1);
        CHECK(MbMaster_Result(&m) == MB_MRES_OK);
    }
    CHECK(g_mb_stats.master_ok >= 100u);
}

static void test_broadcast_master_loop(void)
{
    MbMaster m;
    FakeBus bus;
    MbStats_Reset();
    fake_init(&bus);
    MbMaster_Init(&m);
    MbMaster_SetTimeout(&m, 100u);

    /* Broadcast write then direct readback transaction. */
    CHECK(MbMaster_WriteRegister(&m, 0u, 1u, 42u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_OK && bus.slave.holding[1] == 42u);
    CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_HOLDING, 1u, 1u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_OK);
    CHECK(MbMaster_DataLen(&m) == 2u && MbMaster_Data(&m)[1] == 42u);

    /* Other unit is silent: the slave must not answer. */
    bus.silent = 1;
    CHECK(MbMaster_WriteRegister(&m, 2u, 1u, 77u) == 1);
    CHECK(run_master(&m, &bus, 120u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_TIMEOUT);
    CHECK(bus.slave.holding[1] == 42u);
    bus.silent = 0;

    /* Raw bad CRC request is dropped. */
    uint8_t bad[8];
    size_t n = make_read(bad, 1u, MB_FC_READ_HOLDING, 0u, 1u);
    bad[n - 1u] ^= 0x01u;
    CHECK(MbMaster_StartRaw(&m, bad, n, 1) == 1);
    CHECK(run_master(&m, &bus, 120u) == 1);
    CHECK(MbMaster_Result(&m) == MB_MRES_TIMEOUT);
    CHECK(g_mb_stats.crc_errors >= 1u);
}

static void test_codec(void)
{
    uint16_t regs[2];
    uint8_t bytes[4];

    /* Known ABCD/CDAB/BADC/DCBA register mapping for 0x12345678. */
    Mb_CodecPutU32Regs(MB_BYTE_ORDER_ABCD, 0x12345678u, regs);
    CHECK(regs[0] == 0x1234u && regs[1] == 0x5678u);
    Mb_CodecPutU32Regs(MB_BYTE_ORDER_CDAB, 0x12345678u, regs);
    CHECK(regs[0] == 0x5678u && regs[1] == 0x1234u);
    Mb_CodecPutU32Regs(MB_BYTE_ORDER_BADC, 0x12345678u, regs);
    CHECK(regs[0] == 0x3412u && regs[1] == 0x7856u);
    Mb_CodecPutU32Regs(MB_BYTE_ORDER_DCBA, 0x12345678u, regs);
    CHECK(regs[0] == 0x7856u && regs[1] == 0x3412u);

    /* Every order must round-trip every uint32 boundary pattern. */
    const uint32_t values[] = {
        0x00000000u, 0x00000001u, 0x0000ffffu, 0x00010000u,
        0x7fffffffu, 0x80000000u, 0xffff0000u, 0xffffffffu,
        0x12345678u
    };
    for (unsigned o = 0u; o < MB_BYTE_ORDER_COUNT; ++o) {
        MbByteOrder order = (MbByteOrder)o;
        for (unsigned i = 0u; i < sizeof(values) / sizeof(values[0]); ++i) {
            Mb_CodecPutU32(order, values[i], bytes);
            CHECK(Mb_CodecGetU32(order, bytes) == values[i]);
            Mb_CodecPutU32Regs(order, values[i], regs);
            CHECK(Mb_CodecGetU32Regs(order, regs[0], regs[1]) == values[i]);
        }
        int32_t iv = -1234567;
        Mb_CodecPutI32Regs(order, iv, regs);
        CHECK(Mb_CodecGetI32Regs(order, regs[0], regs[1]) == iv);
        Mb_CodecPutI32(order, iv, bytes);
        CHECK(Mb_CodecGetI32(order, bytes) == iv);

        float fv = -1.5f;
        Mb_CodecPutF32Regs(order, fv, regs);
        float back = Mb_CodecGetF32Regs(order, regs[0], regs[1]);
        uint32_t b1, b2;
        memcpy(&b1, &fv, sizeof(b1));
        memcpy(&b2, &back, sizeof(b2));
        CHECK(b1 == b2);

        float pi = 3.1415926f;
        Mb_CodecPutF32(order, pi, bytes);
        float pback = Mb_CodecGetF32(order, bytes);
        memcpy(&b1, &pi, sizeof(b1));
        memcpy(&b2, &pback, sizeof(b2));
        CHECK(b1 == b2);
    }

    /* Out-of-range selector must not write beyond the array. */
    bytes[0] = 0xaa;
    Mb_CodecPutU32((MbByteOrder)99, 0x12345678u, bytes);
    CHECK(bytes[0] == 0xaa);
    CHECK(Mb_CodecGetU32((MbByteOrder)99, bytes) == 0u);
}

static uint32_t snap_calls;
static uint32_t snap_value;

static uint32_t snap_hook(void)
{
    ++snap_calls;
    return snap_value;
}

static uint32_t snap_alternate(void)
{
    ++snap_calls;
    return (snap_calls & 1u) ? 0x11112222u : 0x33334444u;
}

static void test_counter_snapshot(void)
{
    MbDevice d;
    uint8_t req[MB_RTU_MAX_ADU], tx[MB_RTU_MAX_ADU];
    MbStats_Reset();
    Mb_Init(&d);
    snap_calls = 0u;
    snap_value = 0x0000ffffu;
    Mb_SetCounterHook(&d, snap_hook);

    /* HR6/HR7 must come from exactly one hook call: the 0xFFFF -> 0x10000
     * carry boundary is the classic tearing case. */
    size_t n = make_read(req, 1u, MB_FC_READ_HOLDING, MB_HR_COUNTER_HI, 2u);
    size_t got = Mb_Process(&d, req, n, tx);
    CHECK(got == 9u && tx[3] == 0x00u && tx[4] == 0x00u &&
          tx[5] == 0xffu && tx[6] == 0xffu);
    CHECK(snap_calls == 1u);
    CHECK(g_mb_stats.snapshot_reads == 1u);

    snap_value = 0x00010000u;
    n = make_read(req, 1u, MB_FC_READ_HOLDING, MB_HR_COUNTER_HI, 2u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 9u && tx[3] == 0x00u && tx[4] == 0x01u &&
          tx[5] == 0x00u && tx[6] == 0x00u);
    CHECK(snap_calls == 2u);

    /* A single-register read still takes one coherent snapshot. */
    snap_value = 0x12345678u;
    n = make_read(req, 1u, MB_FC_READ_HOLDING, MB_HR_COUNTER_HI, 1u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 7u && tx[3] == 0x12u && tx[4] == 0x34u);
    CHECK(snap_calls == 3u);
    n = make_read(req, 1u, MB_FC_READ_HOLDING, MB_HR_COUNTER_LO, 1u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 7u && tx[3] == 0x56u && tx[4] == 0x78u);
    CHECK(snap_calls == 4u);

    /* Adversarial hook: if the engine called it twice per request, the high
     * and low words would come from different values. The pair must be the
     * first return value only. */
    snap_calls = 0u;
    Mb_SetCounterHook(&d, snap_alternate);
    n = make_read(req, 1u, MB_FC_READ_HOLDING, MB_HR_COUNTER_HI, 2u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 9u && tx[3] == 0x11u && tx[4] == 0x11u &&
          tx[5] == 0x22u && tx[6] == 0x22u);
    CHECK(snap_calls == 1u);

    /* Without a hook the engine falls back to the stored counter word. */
    Mb_SetCounterHook(&d, NULL);
    Mb_SetCounter(&d, 0x0000fffeu);
    n = make_read(req, 1u, MB_FC_READ_HOLDING, MB_HR_COUNTER_HI, 2u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 9u && tx[3] == 0x00u && tx[4] == 0x00u &&
          tx[5] == 0xffu && tx[6] == 0xfeu);
}

static void test_register_model(void)
{
    MbDevice d;
    uint8_t req[MB_RTU_MAX_ADU], tx[MB_RTU_MAX_ADU];
    MbStats_Reset();
    Mb_Init(&d);

    /* Undefined hole, out-of-map and cross-hole reads -> 02. */
    size_t n = make_read(req, 1u, MB_FC_READ_HOLDING, 16u, 1u);
    size_t got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_ADDRESS);
    n = make_read(req, 1u, MB_FC_READ_HOLDING, MB_HR_HOLE_FIRST, 1u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_ADDRESS);
    n = make_read(req, 1u, MB_FC_READ_HOLDING, MB_HR_COUNTER_LO, 2u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_ADDRESS);

    /* Writes to read-only slots / hole / out-of-map -> 02. */
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_COUNTER_HI, 0x1234u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_ADDRESS);
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_HOLE_FIRST, 1u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_ADDRESS);
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_STATUS_FW, 0u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_ADDRESS);
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, 16u, 0u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_ADDRESS);

    /* A span from a parameter into RO/hole is 02 and must not partially
     * commit: HR5 (scratch) is valid, HR6 (RO) is not. */
    const uint8_t span[4] = {0x11, 0x11, 0x22, 0x22};
    n = make_write_multi(req, 1u, MB_FC_WRITE_REGISTERS,
                         MB_HR_SCRATCH_LO, 2u, 4u, span);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_ADDRESS);
    CHECK(d.holding[MB_HR_SCRATCH_LO] == 0u);

    /* Out-of-range parameter values -> 03, old value unchanged. */
    uint16_t before = d.holding[MB_HR_ENABLE];
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_ENABLE, 3u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_VALUE);
    CHECK(d.holding[MB_HR_ENABLE] == before);
    before = d.holding[MB_HR_PERIOD];
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_PERIOD, 0u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_VALUE);
    CHECK(d.holding[MB_HR_PERIOD] == before);

    /* Multi-write: HR0 valid (0), HR1 invalid (0) -> no partial commit. */
    const uint8_t bad[4] = {0x00, 0x00, 0x00, 0x00};
    before = d.holding[MB_HR_ENABLE];
    uint16_t before1 = d.holding[MB_HR_PERIOD];
    n = make_write_multi(req, 1u, MB_FC_WRITE_REGISTERS,
                         MB_HR_ENABLE, 2u, 4u, bad);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_VALUE);
    CHECK(d.holding[MB_HR_ENABLE] == before &&
          d.holding[MB_HR_PERIOD] == before1);

    /* Scratch pair accepts any bit pattern. */
    const uint8_t scratch[4] = {0xde, 0xad, 0xbe, 0xef};
    n = make_write_multi(req, 1u, MB_FC_WRITE_REGISTERS,
                         MB_HR_SCRATCH_HI, 2u, 4u, scratch);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && d.holding[MB_HR_SCRATCH_HI] == 0xdeadu &&
          d.holding[MB_HR_SCRATCH_LO] == 0xbeefu);

    /* Command register: set fault -> 04; clear must still be accepted while
     * the fault is latched so the peer can always recover. */
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_CMD,
                     MB_HR_CMD_FAULT_SET);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && d.fault == 1u);
    n = make_read(req, 1u, MB_FC_READ_HOLDING, MB_HR_ENABLE, 1u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_DEVICE_FAILURE);
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_CMD,
                     MB_HR_CMD_FAULT_CLEAR);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && d.fault == 0u);
    n = make_read(req, 1u, MB_FC_READ_HOLDING, MB_HR_ENABLE, 1u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 7u && tx[3] == 0x00u && tx[4] == 0x01u);

    /* Unknown command value -> 03, fault state unchanged. */
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_CMD, 0x1234u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_VALUE && d.fault == 0u);

    /* Status zone mirrors the last exception and write count. */
    CHECK(d.holding[MB_HR_STATUS_LAST_EX] == MB_EX_ILLEGAL_VALUE);
    CHECK(d.holding[MB_HR_STATUS_WRITES] > 0u);
}


/* ------------------------------------------------------------------------- */
/* Stage 5: 4-node router (pure C)                                            */
/* ------------------------------------------------------------------------- */
static void test_router_four_nodes(void)
{
    MbRouter r;
    MbRouterConfig cfg;
    const uint8_t units[4] = {1u, 2u, 3u, 4u};
    uint8_t req[MB_RTU_MAX_ADU], tx[MB_RTU_MAX_ADU];
    MbRouterReply rep;

    MbStats_Reset();
    MbRouter_Init(&r, units);
    MbRouter_DefaultConfig(&cfg);

    /* Node 1 is healthy and returns its own HR map (HR1 = 10). */
    size_t n = make_read(req, 1u, MB_FC_READ_HOLDING, 1u, 1u);
    size_t got = MbRouter_Process(&r, &cfg, req, n, tx, &rep);
    CHECK(got == 7u && tx[0] == 1u && tx[3] == 0x00u && tx[4] == 0x0au);
    CHECK(rep.node == 0u && rep.silent == 0u && rep.delay_ms == 0u);

    /* Node 2 has an independent map (HR1 = 20) and configurable latency. */
    n = make_read(req, 2u, MB_FC_READ_HOLDING, 1u, 1u);
    got = MbRouter_Process(&r, &cfg, req, n, tx, &rep);
    CHECK(got == 7u && tx[0] == 2u && tx[4] == 0x14u);
    CHECK(rep.node == 1u && rep.delay_ms == 0u);
    cfg.node2_delay_ms = 30u;
    got = MbRouter_Process(&r, &cfg, req, n, tx, &rep);
    CHECK(got == 7u && rep.delay_ms == 30u && r.delayed_count == 1u);

    /* Every 4th addressed request to node 2 is exception 0x06 and must not
     * execute the request. */
    cfg.node2_busy_every = 4u;
    r.node2_seq = 0u;
    uint8_t busy_seen = 0u;
    for (unsigned i = 0u; i < 4u; ++i) {
        got = MbRouter_Process(&r, &cfg, req, n, tx, &rep);
        if (rep.busy) {
            busy_seen = 1u;
            CHECK(got == 5u && tx[1] == 0x83u && tx[2] == MB_EX_SLAVE_BUSY);
            CHECK(Mb_AduParse(tx, got, &(MbAdu){0}) == MB_ADU_OK);
        } else {
            CHECK(got == 7u && tx[0] == 2u);
        }
    }
    CHECK(busy_seen == 1u && r.busy_count == 1u);

    /* Node 3 offline is completely silent; online serves again. */
    cfg.node3_online = 0u;
    n = make_read(req, 3u, MB_FC_READ_HOLDING, 1u, 1u);
    got = MbRouter_Process(&r, &cfg, req, n, tx, &rep);
    CHECK(got == 0u && rep.silent == 1u && r.silent_count[2] == 1u);
    cfg.node3_online = 1u;
    got = MbRouter_Process(&r, &cfg, req, n, tx, &rep);
    CHECK(got == 7u && tx[0] == 3u && tx[4] == 0x1eu);

    /* Node 4 bad CRC: the frame must fail the CRC check exactly once. */
    cfg.node4_bad_crc = 1u;
    n = make_read(req, 4u, MB_FC_READ_HOLDING, 1u, 1u);
    got = MbRouter_Process(&r, &cfg, req, n, tx, &rep);
    CHECK(got == 7u && rep.bad_crc == 1u && r.bad_crc_count == 1u);
    MbAdu parsed;
    CHECK(Mb_AduParse(tx, got, &parsed) == MB_ADU_BAD_CRC);

    /* Node 4 wrong unit: valid CRC, unit 1, so the master rejects on unit. */
    cfg.node4_bad_crc = 0u;
    cfg.node4_wrong_unit = 1u;
    got = MbRouter_Process(&r, &cfg, req, n, tx, &rep);
    CHECK(got == 7u && rep.wrong_unit == 1u && r.wrong_unit_count == 1u);
    CHECK(Mb_AduParse(tx, got, &parsed) == MB_ADU_OK && parsed.unit == 1u);

    /* Broadcast write reaches every online node, with zero reply. */
    cfg.node4_wrong_unit = 0u;
    n = make_write16(req, 0u, MB_FC_WRITE_REGISTER, 1u, 42u);
    got = MbRouter_Process(&r, &cfg, req, n, tx, &rep);
    CHECK(got == 0u && rep.silent == 1u);
    CHECK(r.dev[0].holding[1] == 42u && r.dev[1].holding[1] == 42u &&
          r.dev[2].holding[1] == 42u && r.dev[3].holding[1] == 42u);

    /* Bus control frame: node 3 offline/online, unknown commands consumed. */
    uint8_t ctl_tx[MB_RTU_MAX_ADU];
    size_t ctl_len = 99u;
    n = make_write16(req, 0u, MB_FC_WRITE_REGISTER, MB_RTR_CMD_REG,
                     MB_RTR_CMD_NODE3_OFFLINE);
    CHECK(MbRouter_ControlFrame(&r, &cfg, req, n, ctl_tx, &ctl_len) == 1);
    CHECK(cfg.node3_online == 0u && r.cmd_count == 1u && ctl_len == 0u);

    /* Unicast control is acknowledged with an FC06 echo. */
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_RTR_CMD_REG,
                     MB_RTR_CMD_NODE3_ONLINE);
    CHECK(MbRouter_ControlFrame(&r, &cfg, req, n, ctl_tx, &ctl_len) == 1);
    CHECK(cfg.node3_online == 1u && ctl_len == 8u);
    CHECK(memcmp(ctl_tx, req, 6u) == 0 && Mb_Crc16(ctl_tx, 8u) == 0u);

    n = make_write16(req, 0u, MB_FC_WRITE_REGISTER, MB_RTR_CMD_REG, 0x9999u);
    uint32_t errs = g_mb_stats.errors;
    CHECK(MbRouter_ControlFrame(&r, &cfg, req, n, ctl_tx, &ctl_len) == 1);
    CHECK(g_mb_stats.errors == errs + 1u);
}

/* ------------------------------------------------------------------------- */
/* Stage 5: non-blocking scheduler with a deterministic fake multi-drop bus    */
/* ------------------------------------------------------------------------- */
typedef struct {
    MbDevice slave[5];
    uint8_t silent[5];
    uint8_t bad_crc[5];
    uint8_t wrong_unit[5];
    uint8_t req[MB_RTU_MAX_ADU];
    uint8_t rsp[MB_RTU_MAX_ADU];
    uint16_t req_len;
    uint16_t rsp_len;
    uint8_t delivered;
    uint32_t now;
    uint32_t ready_at;
    uint32_t rsp_delay_ms;
    uint8_t order_unit[64];
    uint8_t order_fc[64];
    uint8_t order_count;
} SchedBus;

static int sched_send(void *ctx, const uint8_t *adu, size_t len)
{
    SchedBus *b = (SchedBus *)ctx;
    if (len > sizeof(b->req))
        return -1;
    memcpy(b->req, adu, len);
    b->req_len = (uint16_t)len;
    b->delivered = 0u;
    b->rsp_len = 0u;

    if (b->order_count < 64u) {
        b->order_unit[b->order_count] = adu[0];
        b->order_fc[b->order_count] = adu[1];
        b->order_count++;
    }

    uint8_t unit = adu[0];
    if (unit >= 1u && unit <= 4u) {
        if (b->silent[unit])
            return 0;
        b->rsp_len = (uint16_t)Mb_Process(&b->slave[unit], adu, len, b->rsp);
        if (b->rsp_len == 0u)
            return 0;
        if (b->bad_crc[unit])
            b->rsp[b->rsp_len - 1u] ^= 0x01u;
        if (b->wrong_unit[unit]) {
            b->rsp[0] = 1u;
            b->rsp_len = (uint16_t)Mb_AduFinish(b->rsp, b->rsp_len - 2u);
        }
        b->ready_at = b->now + b->rsp_delay_ms;
    }
    return 0;
}

static int sched_tx_busy(void *ctx)
{
    (void)ctx;
    return 0;
}

static size_t sched_recv(void *ctx, uint8_t *buf, size_t cap)
{
    SchedBus *b = (SchedBus *)ctx;
    if (b->delivered || (int32_t)(b->now - b->ready_at) < 0)
        return 0u;
    b->delivered = 1u;
    if (b->rsp_len == 0u || b->rsp_len > cap) {
        b->rsp_len = 0u;
        return 0u;
    }
    size_t n = b->rsp_len;
    memcpy(buf, b->rsp, n);
    b->rsp_len = 0u;
    return n;
}

static uint32_t sched_now(void *ctx)
{
    return ((SchedBus *)ctx)->now;
}

static uint32_t sched_now_us(void *ctx)
{
    return ((SchedBus *)ctx)->now * 1000u;
}

static const MbTransport sched_transport = {
    sched_send, sched_tx_busy, sched_recv, sched_now, sched_now_us
};

static void sched_bus_init(SchedBus *b)
{
    memset(b, 0, sizeof(*b));
    b->rsp_delay_ms = 2u;
    for (uint8_t u = 1u; u <= 4u; ++u) {
        Mb_Init(&b->slave[u]);
        Mb_SetUnit(&b->slave[u], u);
    }
}

static void sched_pump(MbSched *s, SchedBus *b, uint32_t until)
{
    while ((int32_t)(b->now - until) < 0) {
        (void)MbSched_Poll(s, b->now);
        b->now++;
    }
}

static void test_sched_write_priority(void)
{
    MbMaster m;
    MbSched s;
    SchedBus b;

    MbStats_Reset();
    sched_bus_init(&b);
    MbMaster_Init(&m);
    MbMaster_SetTimeout(&m, 500u);
    MbSched_Init(&s, &m, &sched_transport, &b, 0u);
    MbSched_SetPollPeriod(&s, 100u);
    CHECK(MbSched_AddNode(&s, 1u, 0u) == 1);
    CHECK(MbSched_AddNode(&s, 2u, 0u) == 1);
    CHECK(MbSched_AddPoll(&s, 1u, MB_FC_READ_HOLDING, 0u, 2u, 0u) == 1);
    CHECK(MbSched_AddPoll(&s, 2u, MB_FC_READ_HOLDING, 0u, 2u, 0u) == 1);

    /* First poll to unit 1 is on the wire. */
    (void)MbSched_Poll(&s, 0u);
    CHECK(b.order_count == 1u && b.order_unit[0] == 1u &&
          b.order_fc[0] == MB_FC_READ_HOLDING);

    /* Queue a control write while the read transaction is still waiting. */
    const uint16_t value = 0x1234u;
    CHECK(MbSched_PostWrite(&s, 1u, MB_FC_WRITE_REGISTER, MB_HR_SCRATCH_HI,
                            1u, &value, 0u) == 1);

    /* At t=100 the read completes, but the scheduler keeps a 2 ms t3.5-like
     * gap. When the next frame may start, unit 2's poll is already due and
     * the queued write must still be inserted first. */
    b.now = 100u;
    (void)MbSched_Poll(&s, b.now);
    CHECK(b.order_count == 1u);
    b.now = 102u;
    (void)MbSched_Poll(&s, b.now);
    CHECK(b.order_count == 2u && b.order_unit[1] == 1u &&
          b.order_fc[1] == MB_FC_WRITE_REGISTER);
    CHECK(g_mb_stats.sched_write_bypass == 1u);

    b.now = 104u;
    (void)MbSched_Poll(&s, b.now);
    CHECK(g_mb_stats.sched_writes_ok == 1u);
    CHECK(g_mb_stats.sched_write_latency_last_ms == 104u);
    b.now = 106u;
    (void)MbSched_Poll(&s, b.now);
    CHECK(b.order_count == 3u && b.order_unit[2] == 2u);
    CHECK(MbSched_PendingWrites(&s) == 0);
    CHECK(b.slave[1].holding[MB_HR_SCRATCH_HI] == value);

    /* Queue depth is bounded and rejects do not corrupt the ring. */
    for (unsigned i = 0u; i < MB_SCHED_MAX_WRITES; ++i)
        CHECK(MbSched_PostWrite(&s, 1u, MB_FC_WRITE_REGISTER,
                                MB_HR_SCRATCH_LO, 1u, &value, 104u) == 1);
    CHECK(MbSched_PostWrite(&s, 1u, MB_FC_WRITE_REGISTER, MB_HR_SCRATCH_LO,
                            1u, &value, 104u) == 0);
    CHECK(g_mb_stats.sched_queue_drops == 1u);
    CHECK(MbSched_PendingWrites(&s) == (int)MB_SCHED_MAX_WRITES);
}

static void test_sched_backoff_and_recovery(void)
{
    MbMaster m;
    MbSched s;
    SchedBus b;

    MbStats_Reset();
    sched_bus_init(&b);
    b.silent[3] = 1u;
    MbMaster_Init(&m);
    MbMaster_SetTimeout(&m, 100u);
    MbSched_Init(&s, &m, &sched_transport, &b, 0u);
    MbSched_SetPollPeriod(&s, 50u);
    CHECK(MbSched_AddNode(&s, 1u, 0u) == 1);
    CHECK(MbSched_AddNode(&s, 3u, 0u) == 1);
    CHECK(MbSched_AddPoll(&s, 1u, MB_FC_READ_HOLDING, 0u, 1u, 0u) == 1);
    CHECK(MbSched_AddPoll(&s, 3u, MB_FC_READ_HOLDING, 0u, 1u, 0u) == 1);

    sched_pump(&s, &b, 450u);
    const MbSchedNode *n3 = MbSched_Node(&s, 3u);
    CHECK(n3 != NULL && n3->state == MB_NODE_OFFLINE);
    CHECK(g_mb_stats.sched_offline_events == 1u);
    CHECK(MbSched_NodeOk(&s, 1u) > 0u);

    /* First backoff probe at +500 ms, then 1 s / 2 s / 4 s. */
    sched_pump(&s, &b, 1100u);
    n3 = MbSched_Node(&s, 3u);
    CHECK(n3->backoff_index == 1u);
    CHECK(g_mb_stats.sched_probe_attempts == 1u);
    CHECK(g_mb_stats.sched_probe_fail == 1u);

    sched_pump(&s, &b, 2200u);
    n3 = MbSched_Node(&s, 3u);
    CHECK(n3->backoff_index == 2u);
    CHECK(g_mb_stats.sched_probe_attempts == 2u);

    /* Restore the line before the 4 s probe: the next probe succeeds and the
     * node returns to ONLINE with the normal poll period. */
    b.silent[3] = 0u;
    sched_pump(&s, &b, 4300u);
    n3 = MbSched_Node(&s, 3u);
    CHECK(n3->state == MB_NODE_ONLINE);
    CHECK(g_mb_stats.sched_restores >= 1u);
    CHECK(g_mb_stats.sched_probe_ok >= 1u);
    CHECK(n3->backoff_index == 0u && n3->consecutive_fail == 0u);

    uint32_t ok_after = MbSched_NodeOk(&s, 3u);
    sched_pump(&s, &b, 4600u);
    CHECK(MbSched_NodeOk(&s, 3u) > ok_after);
}

static void test_sched_malformed_isolation(void)
{
    MbMaster m;
    MbSched s;
    SchedBus b;

    MbStats_Reset();
    sched_bus_init(&b);
    b.bad_crc[4] = 1u;
    MbMaster_Init(&m);
    MbMaster_SetTimeout(&m, 100u);
    MbSched_Init(&s, &m, &sched_transport, &b, 0u);
    MbSched_SetPollPeriod(&s, 50u);
    CHECK(MbSched_AddNode(&s, 1u, 0u) == 1);
    CHECK(MbSched_AddNode(&s, 4u, 0u) == 1);
    CHECK(MbSched_AddPoll(&s, 1u, MB_FC_READ_HOLDING, 0u, 1u, 0u) == 1);
    CHECK(MbSched_AddPoll(&s, 4u, MB_FC_READ_HOLDING, 0u, 1u, 0u) == 1);

    sched_pump(&s, &b, 600u);
    CHECK(g_mb_stats.sched_bad_crc >= 1u);
    CHECK(g_mb_stats.sched_polls_ok > 0u);      /* node 1 never disturbed */
    CHECK(MbSched_NodeOk(&s, 1u) > 0u);

    /* The queue still drains while node 4 keeps sending broken frames. */
    const uint16_t value = 55u;
    CHECK(MbSched_PostWrite(&s, 1u, MB_FC_WRITE_REGISTER, MB_HR_SCRATCH_LO,
                            1u, &value, b.now) == 1);
    sched_pump(&s, &b, 700u);
    CHECK(MbSched_PendingWrites(&s) == 0);
    CHECK(g_mb_stats.sched_writes_ok == 1u);
    CHECK(b.slave[1].holding[MB_HR_SCRATCH_LO] == value);

    /* Now send valid-CRC frames with unit 1 while talking to unit 4. The
     * master must reject on UNIT, not crash or leak a transaction. */
    b.bad_crc[4] = 0u;
    b.wrong_unit[4] = 1u;
    sched_pump(&s, &b, 3000u);
    CHECK(g_mb_stats.sched_bad_unit >= 1u);
    CHECK(MbSched_NodeOk(&s, 1u) > 0u);
    CHECK(!MbSched_Busy(&s));
}


/* ------------------------------------------------------------------------- */
/* Stage 6: FC08 diagnostics                                                  */
/* ------------------------------------------------------------------------- */
static size_t make_diag(uint8_t *adu, uint8_t unit, uint16_t sub,
                        const uint8_t *data, size_t data_len)
{
    uint8_t buf[2 + 8];
    put16(buf, sub);
    if (data_len != 0u)
        memcpy(buf + 2, data, data_len);
    return make_adu(adu, unit, MB_FC_DIAGNOSTICS, buf, 2u + data_len);
}

static void test_fc08_slave(void)
{
    MbDevice d;
    uint8_t req[MB_RTU_MAX_ADU], tx[MB_RTU_MAX_ADU];
    MbStats_Reset();
    Mb_Init(&d);

    /* 0x0000 echo: the complete query payload comes back unchanged. */
    const uint8_t echo[4] = {0x12u, 0x34u, 0x56u, 0x78u};
    size_t n = make_diag(req, 1u, MB_DIAG_RETURN_QUERY, echo, sizeof(echo));
    size_t got = Mb_Process(&d, req, n, tx);
    CHECK(got == 10u && tx[2] == 0x00u && tx[3] == 0x00u);
    CHECK(memcmp(tx + 4u, echo, sizeof(echo)) == 0);
    check_crc(tx, got);

    /* Counter sub-functions report the current counter including the request
     * itself for frames_rx/requests. */
    uint16_t before;
    CHECK(g_mb_stats.frames_rx == 1u && g_mb_stats.requests == 1u);
    n = make_diag(req, 1u, MB_DIAG_BUS_MESSAGE_COUNT, NULL, 0u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && tx[2] == 0x00u && tx[3] == 0x0Bu);
    CHECK(((uint16_t)tx[4] << 8 | tx[5]) == 2u);

    n = make_diag(req, 1u, MB_DIAG_BUS_COMM_ERROR_COUNT, NULL, 0u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && tx[3] == 0x0Cu && tx[4] == 0u && tx[5] == 0u);

    /* Broadcast write stays silent and increments no_response. */
    n = make_write16(req, 0u, MB_FC_WRITE_REGISTER, MB_HR_PERIOD, 42u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 0u && d.holding[MB_HR_PERIOD] == 42u);
    CHECK(g_mb_stats.broadcast_writes == 1u && g_mb_stats.no_response == 1u);

    /* Bad CRC increments crc_errors but not requests. */
    before = (uint16_t)g_mb_stats.requests;
    n = make_read(req, 1u, MB_FC_READ_HOLDING, 0u, 1u);
    req[n - 1u] ^= 0x01u;
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 0u && g_mb_stats.crc_errors == 1u);
    CHECK((uint16_t)g_mb_stats.requests == before);

    /* Exception reply increments exception_replies. */
    n = make_read(req, 1u, MB_FC_READ_HOLDING, 16u, 1u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[1] == (MB_FC_READ_HOLDING | 0x80u));
    CHECK(g_mb_stats.exception_replies == 1u);

    /* 0x000F reads no_response; 0x000D reads exception_replies. */
    n = make_diag(req, 1u, MB_DIAG_SERVER_NO_RESPONSE, NULL, 0u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && tx[3] == 0x0Fu && tx[4] == 0u && tx[5] == 1u);
    n = make_diag(req, 1u, MB_DIAG_BUS_EXCEPTION_COUNT, NULL, 0u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && tx[3] == 0x0Du && tx[4] == 0u && tx[5] == 1u);

    /* Unknown sub-function -> exception 01. */
    n = make_diag(req, 1u, 0x1234u, NULL, 0u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_FUNCTION);

    /* Lab snapshot is atomic and matches g_mb_stats byte for byte. */
    uint32_t frames = g_mb_stats.frames_rx;
    uint32_t crc = g_mb_stats.crc_errors;
    uint32_t ex = g_mb_stats.exception_replies;
    uint32_t reqs = g_mb_stats.requests;
    uint32_t noresp = g_mb_stats.no_response;
    uint32_t ignored = g_mb_stats.ignored_frames;
    uint32_t bcast = g_mb_stats.broadcast_writes;
    n = make_diag(req, 1u, MB_DIAG_LAB_SNAPSHOT, NULL, 0u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 34u);
    const uint8_t *p = tx + 4u;
    const uint32_t expect[7] = {frames + 1u, crc, ex, reqs + 1u, noresp,
                                ignored, bcast};
    for (unsigned i = 0u; i < 7u; ++i) {
        uint32_t v = ((uint32_t)p[4u * i] << 24) |
                     ((uint32_t)p[4u * i + 1u] << 16) |
                     ((uint32_t)p[4u * i + 2u] << 8) | p[4u * i + 3u];
        CHECK(v == expect[i]);
    }

    /* Clear counters: exactly the FC08-visible diagnostic set is zeroed. */
    n = make_diag(req, 1u, MB_DIAG_CLEAR_COUNTERS, NULL, 0u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 6u && tx[2] == 0x00u && tx[3] == 0x0Au);
    CHECK(g_mb_stats.frames_rx == 0u && g_mb_stats.requests == 0u);
    CHECK(g_mb_stats.crc_errors == 0u && g_mb_stats.exception_replies == 0u);
    CHECK(g_mb_stats.no_response == 0u && g_mb_stats.diag_clears == 1u);
    CHECK(g_mb_stats.responses > 0u);

    /* Safe-config registers: unicast write stages, broadcast is refused. */
    n = make_write16(req, 0u, MB_FC_WRITE_REGISTER, MB_HR_CFG_BAUD,
                     MB_HR_BAUD_CODE(9600u));
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 0u && d.holding[MB_HR_CFG_BAUD] ==
                            MB_HR_BAUD_CODE(115200u));
    CHECK(d.cfg_cmd == MB_CFG_CMD_NONE);

    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_CFG_BAUD,
                     MB_HR_BAUD_CODE(9600u));
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && d.holding[MB_HR_CFG_BAUD] ==
                            MB_HR_BAUD_CODE(9600u));
    CHECK(d.cfg_cmd == MB_CFG_CMD_BAUD);
    d.cfg_cmd = MB_CFG_CMD_NONE;

    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_CFG_UNIT, 2u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && d.holding[MB_HR_CFG_UNIT] == 2u);
    CHECK(d.cfg_cmd == MB_CFG_CMD_UNIT);
    d.cfg_cmd = MB_CFG_CMD_NONE;

    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_CFG_COMMIT, 0u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_VALUE);
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_CFG_COMMIT,
                     MB_HR_CFG_COMMIT_MAGIC);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && d.cfg_cmd == MB_CFG_CMD_COMMIT);
    d.cfg_cmd = MB_CFG_CMD_NONE;

    /* Status block reflects the mirrored fields and rejects writes. */
    d.cfg_state = MB_CFG_STATE_TRIAL;
    d.cfg_rollbacks = 3u;
    d.cfg_commits = 2u;
    d.cfg_rst_cause = MB_RST_IWDG;
    n = make_read(req, 1u, MB_FC_READ_HOLDING, MB_HR_STATUS_CFG_STATE, 4u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 13u && tx[4] == 1u && tx[6] == 3u && tx[8] == 2u &&
          tx[10] == MB_RST_IWDG);
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_STATUS_CFG_STATE, 0u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_ADDRESS);

    /* Hang command only arms the device-layer flag. */
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_CMD, MB_HR_CMD_HANG);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && d.hang_request == 1u);
    n = make_write16(req, 0u, MB_FC_WRITE_REGISTER, MB_HR_CMD, MB_HR_CMD_HANG);
    (void)Mb_Process(&d, req, n, tx);
    CHECK(d.hang_request == 1u);      /* broadcast did not re-arm anything */
}

/* ------------------------------------------------------------------------- */
/* Stage 6: RTT histogram                                                     */
/* ------------------------------------------------------------------------- */
static void test_rtt_histogram(void)
{
    MbRttStats r;
    MbRtt_Reset(&r);
    CHECK(MbRtt_BinOf(0u) == 0u);
    CHECK(MbRtt_BinOf(99u) == 0u);
    CHECK(MbRtt_BinOf(100u) == 1u);
    CHECK(MbRtt_BinOf(6399u) == 63u);
    CHECK(MbRtt_BinOf(6400u) == 64u);
    CHECK(MbRtt_BinOf(14399u) == 71u);
    CHECK(MbRtt_BinOf(14400u) == 72u);
    CHECK(MbRtt_BinOf(78400u) == 79u);

    for (uint32_t v = 1000u; v <= 10000u; v += 1000u)
        MbRtt_Add(&r, v);
    CHECK(r.samples == 10u);
    CHECK(r.min_us == 1000u && r.max_us == 10000u);
    CHECK(r.p50_us >= 5000u && r.p50_us <= 5100u);
    CHECK(r.p99_us >= 10000u && r.p99_us <= 10400u);

    MbRtt_Add(&r, 78400u);
    CHECK(r.overflow == 1u && r.max_us == 78400u);

    /* Master integration: one 1 ms simulated reply must produce one sample. */
    MbMaster m;
    FakeBus bus;
    MbStats_Reset();
    fake_init(&bus);
    MbMaster_Init(&m);
    MbMaster_SetTimeout(&m, 100u);
    CHECK(MbMaster_Read(&m, 1u, MB_FC_READ_HOLDING, 0u, 2u) == 1);
    CHECK(run_master(&m, &bus, 1u) == 1);
    CHECK(g_mb_rtt.samples == 1u);
    CHECK(g_mb_rtt.min_us == 1000u && g_mb_rtt.max_us == 1000u);
    CHECK(g_mb_stats.rtt_samples == 1u && g_mb_stats.rtt_min_us == 1000u);
    CHECK(g_mb_stats.rtt_p50_us == 1100u && g_mb_stats.rtt_p99_us == 1100u);
}

/* ------------------------------------------------------------------------- */
/* Stage 6: safe parameter guard                                              */
/* ------------------------------------------------------------------------- */
typedef struct {
    uint8_t unit;
    uint32_t baud;
    unsigned apply_calls;
    unsigned persist_calls;
    int apply_ok;
    int persist_ok;
    uint8_t last_unit;
    uint32_t last_baud;
} ParamFake;

static int param_fake_apply(void *ctx, uint8_t unit, uint32_t baud)
{
    ParamFake *f = (ParamFake *)ctx;
    f->apply_calls++;
    if (!f->apply_ok)
        return 0;
    f->unit = unit;
    f->baud = baud;
    f->last_unit = unit;
    f->last_baud = baud;
    return 1;
}

static int param_fake_persist(void *ctx, uint8_t unit, uint32_t baud)
{
    ParamFake *f = (ParamFake *)ctx;
    (void)unit;
    (void)baud;
    f->persist_calls++;
    return f->persist_ok;
}

static void test_param_guard(void)
{
    MbParam p;
    ParamFake f;
    memset(&f, 0, sizeof(f));
    f.apply_ok = 1;
    f.persist_ok = 1;
    MbParam_Init(&p, 1u, 115200u, 7000u, param_fake_apply,
                 param_fake_persist, &f);

    CHECK(MbParam_Request(&p, 1u, 9600u) == 1);
    CHECK(p.state == MB_PARAM_PENDING && MbParam_PendingApply(&p));
    CHECK(MbParam_Confirm(&p, 100u) == 0);   /* confirm only in trial */
    CHECK(MbParam_ApplyPending(&p, 1000u) == 1);
    CHECK(p.state == MB_PARAM_TRIAL && MbParam_IsTrial(&p));
    CHECK(f.unit == 1u && f.baud == 9600u && p.trials == 1u);

    CHECK(MbParam_Request(&p, 1u, 115200u) == 0);  /* one at a time */
    CHECK(MbParam_Confirm(&p, 2000u) == 1);
    CHECK(p.state == MB_PARAM_COMMITTED && p.commits == 1u);
    CHECK(f.persist_calls == 0u);
    MbParam_Tick(&p, 2001u);
    CHECK(f.persist_calls == 1u && f.unit == 1u && f.baud == 9600u);
    CHECK(p.persist_pending == 0u);

    /* Rollback exactly on the deadline: 1000 ms apply + 7000 ms window. */
    CHECK(MbParam_Request(&p, 1u, 115200u) == 1);
    CHECK(MbParam_ApplyPending(&p, 3000u) == 1);
    CHECK(p.state == MB_PARAM_TRIAL);
    MbParam_Tick(&p, 9999u);
    CHECK(p.state == MB_PARAM_TRIAL && p.rollbacks == 0u);
    MbParam_Tick(&p, 10000u);
    CHECK(p.state == MB_PARAM_IDLE && p.rollbacks == 1u && p.timeouts == 1u);
    CHECK(f.baud == 9600u && f.last_baud == 9600u);

    /* Apply failure keeps the request pending and retries. */
    f.apply_ok = 0;
    CHECK(MbParam_Request(&p, 1u, 19200u) == 1);
    CHECK(MbParam_ApplyPending(&p, 11000u) == 0);
    CHECK(p.state == MB_PARAM_PENDING && p.apply_errors == 1u);
    f.apply_ok = 1;
    CHECK(MbParam_ApplyPending(&p, 11001u) == 1);
    CHECK(p.state == MB_PARAM_TRIAL);

    /* Same-parameter request is rejected. */
    CHECK(MbParam_Request(&p, 1u, 19200u) == 0);
    CHECK(p.rejects >= 1u);

    /* Persist failure is counted, not retried forever. */
    f.persist_ok = 0;
    CHECK(MbParam_Confirm(&p, 12000u) == 1);
    MbParam_Tick(&p, 12001u);
    CHECK(p.persist_errors == 1u && p.persist_pending == 0u);

    /* Factory command follows the same trial/confirm path. */
    MbParam_Init(&p, 1u, 9600u, 7000u, param_fake_apply,
                 param_fake_persist, &f);
    f.persist_ok = 1;
    CHECK(MbParam_Factory(&p, MB_HR_CFG_UNIT_DEFAULT,
                          MB_HR_CFG_BAUD_DEFAULT) == 1);
    CHECK(MbParam_FactoryPending(&p));
    CHECK(MbParam_ApplyPending(&p, 100u) == 1);
    CHECK(p.state == MB_PARAM_TRIAL);
    CHECK(MbParam_Confirm(&p, 200u) == 1);
    MbParam_Tick(&p, 201u);
    CHECK(p.state == MB_PARAM_COMMITTED && f.persist_calls >= 2u);
    CHECK(f.last_baud == 115200u && f.last_unit == 1u);
}

static void test_timing_boundary(void)
{
    uint32_t t15 = 0u, t35 = 0u;

    /* 9600 and 115200 are the previously measured anchors. */
    Mb_TimingForBaud(9600u, &t15, &t35);
    CHECK(t15 == 1719u && t35 == 4011u);
    Mb_TimingForBaud(115200u, &t15, &t35);
    CHECK(t15 == 846u && t35 == 1846u);

    /* 19200 is the exact switch-over: still 1.5/3.5 character times. */
    Mb_TimingForBaud(19200u, &t15, &t35);
    CHECK(t15 == 860u && t35 == 2006u);

    /* Above 19200 the fixed 750/1750 us minimum applies. */
    Mb_TimingForBaud(38400u, &t15, &t35);
    CHECK(t15 == 1037u && t35 == 2037u);
}

static void test_cfg_busy_exception(void)
{
    MbDevice d;
    uint8_t req[MB_RTU_MAX_ADU], tx[MB_RTU_MAX_ADU];
    MbStats_Reset();
    Mb_Init(&d);

    /* TRIAL window: a second baud/unit/factory request is 06, the target
     * register and the pending command are left untouched. */
    d.cfg_state = MB_CFG_STATE_TRIAL;
    d.cfg_busy = 1u;

    size_t n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_CFG_BAUD,
                            MB_HR_BAUD_CODE(19200u));
    size_t got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[1] == (MB_FC_WRITE_REGISTER | 0x80u) &&
          tx[2] == MB_EX_SLAVE_BUSY);
    CHECK(d.holding[MB_HR_CFG_BAUD] == MB_HR_BAUD_CODE(115200u));
    CHECK(d.cfg_cmd == MB_CFG_CMD_NONE);

    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_CFG_UNIT, 2u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_SLAVE_BUSY);
    CHECK(d.holding[MB_HR_CFG_UNIT] == 1u && d.cfg_cmd == MB_CFG_CMD_NONE);

    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_CFG_FACTORY,
                     MB_HR_CFG_FACTORY_MAGIC);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_SLAVE_BUSY);
    CHECK(d.cfg_cmd == MB_CFG_CMD_NONE);

    /* Confirmation is not a change request and must still pass. */
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_CFG_COMMIT,
                     MB_HR_CFG_COMMIT_MAGIC);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && d.cfg_cmd == MB_CFG_CMD_COMMIT);
    d.cfg_cmd = MB_CFG_CMD_NONE;

    /* PENDING window: cfg_state is still IDLE but a change is in flight. */
    d.cfg_state = MB_CFG_STATE_IDLE;
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_CFG_UNIT, 2u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 5u && tx[2] == MB_EX_SLAVE_BUSY);
    CHECK(d.holding[MB_HR_CFG_UNIT] == 1u);

    /* Once the guard is idle again the same request is accepted normally. */
    d.cfg_busy = 0u;
    n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, MB_HR_CFG_UNIT, 2u);
    got = Mb_Process(&d, req, n, tx);
    CHECK(got == 8u && d.holding[MB_HR_CFG_UNIT] == 2u &&
          d.cfg_cmd == MB_CFG_CMD_UNIT);
    d.cfg_cmd = MB_CFG_CMD_NONE;
}

static void test_regmap_consistency(void)
{
    MbDevice d;
    uint8_t req[MB_RTU_MAX_ADU], tx[MB_RTU_MAX_ADU];
    MbStats_Reset();
    Mb_Init(&d);

    CHECK(MB_RMAP_ENTRY_COUNT ==
          MB_RMAP_COIL_COUNT + MB_RMAP_DI_COUNT + MB_RMAP_INPUT_COUNT +
              MB_RMAP_HOLDING_COUNT);

    for (size_t i = 0u; i < MB_RMAP_ENTRY_COUNT; ++i) {
        const MbRegmapEntry *e = &g_mb_regmap[i];
        size_t n, got;

        if (e->kind == MB_RMAP_KIND_COIL) {
            n = make_read(req, 1u, MB_FC_READ_COILS, e->addr, 1u);
            got = Mb_Process(&d, req, n, tx);
            CHECK(got == 6u);
        } else if (e->kind == MB_RMAP_KIND_DI) {
            n = make_read(req, 1u, MB_FC_READ_DISCRETE, e->addr, 1u);
            got = Mb_Process(&d, req, n, tx);
            CHECK(got == 6u);
        } else if (e->kind == MB_RMAP_KIND_IR) {
            n = make_read(req, 1u, MB_FC_READ_INPUT, e->addr, 1u);
            got = Mb_Process(&d, req, n, tx);
            CHECK(got == 7u);
        } else {
            n = make_read(req, 1u, MB_FC_READ_HOLDING, e->addr, 1u);
            got = Mb_Process(&d, req, n, tx);
            if (e->access == MB_RMAP_ACCESS_NA || e->access == MB_RMAP_ACCESS_WO)
                CHECK(got == (e->access == MB_RMAP_ACCESS_NA ? 5u : 7u));
            if (e->access == MB_RMAP_ACCESS_NA)
                CHECK(tx[2] == MB_EX_ILLEGAL_ADDRESS);

            n = make_write16(req, 1u, MB_FC_WRITE_REGISTER, e->addr, e->min);
            got = Mb_Process(&d, req, n, tx);
            if (e->access == MB_RMAP_ACCESS_RO ||
                e->access == MB_RMAP_ACCESS_NA)
                CHECK(got == 5u && tx[2] == MB_EX_ILLEGAL_ADDRESS);
            else
                CHECK(got == 8u);
            d.cfg_cmd = MB_CFG_CMD_NONE;
            d.cfg_busy = 0u;
        }
    }
}

int main(void)
{
    test_crc_and_adu();
    test_slave_functions();
    test_exceptions();
    test_broadcast_and_filters();
    test_master();
    test_broadcast_master_loop();
    test_codec();
    test_counter_snapshot();
    test_register_model();
    test_router_four_nodes();
    test_sched_write_priority();
    test_sched_backoff_and_recovery();
    test_sched_malformed_isolation();
    test_fc08_slave();
    test_rtt_histogram();
    test_param_guard();
    test_timing_boundary();
    test_cfg_busy_exception();
    test_regmap_consistency();

    if (failures != 0) {
        printf("Modbus RTU host tests FAILED: %d check(s)\n", failures);
        return 1;
    }
    printf("Modbus RTU host tests PASS\n");
    return 0;
}
