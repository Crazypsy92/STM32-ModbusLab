/**
 * @file modbus.h
 * @brief MCU-independent Modbus RTU codec, slave map and request engine API.
 *
 * This layer contains no STM32/LL/HAL include. It is shared by the firmware and
 * by the GCC host test suite, so every protocol rule can be exercised off-target.
 *
 * Frame limits: a complete RTU ADU is 4..256 bytes (unit + PDU + CRC-16).
 * CRC-16/MODBUS is transmitted low byte first.
 */
#ifndef MODBUS_H
#define MODBUS_H

#include <stddef.h>
#include <stdint.h>

/** @brief MB_RTU_MAX_ADU. */
#define MB_RTU_MAX_ADU 256u
/** @brief MB_RTU_MIN_ADU. */
#define MB_RTU_MIN_ADU 4u
/** @brief MB_RTU_MAX_PDU. */
#define MB_RTU_MAX_PDU 253u /* 256 - unit - CRC */
/** @brief MB_BROADCAST_ID. */
#define MB_BROADCAST_ID 0u
/** @brief MB_UNIT_ID. */
#define MB_UNIT_ID 1u

/* Device image used by the lab profile. Kept small and deterministic. */
/** @brief MB_COIL_COUNT. */
#define MB_COIL_COUNT 8u
/** @brief MB_DI_COUNT. */
#define MB_DI_COUNT 4u
/** @brief MB_INPUT_COUNT. */
#define MB_INPUT_COUNT 8u
/** @brief MB_HOLDING_COUNT. */
#define MB_HOLDING_COUNT 32u

/*
 * Holding-register partition (Stage 4 industrial map).
 *
 *   0x0000..0x0005  read/write parameter zone
 *   0x0006..0x0007  read-only 32-bit counter (high word, low word)
 *   0x0008..0x000B  undefined hole (any access -> exception 02)
 *   0x000C..0x000E  read-only status zone
 *   0x000F          write-only test command register
 *   0x0010..0x0017  unmapped (kept illegal for the Stage 4 regression)
 *   0x0018..0x001F  Stage 6 safe-config zone (FC06 writes only)
 *
 * A write to a read-only slot or across the hole returns 02. A value outside
 * the slot's allowed range returns 03 and leaves the old register untouched.
 * A second baud/unit/factory change request while one is pending or inside its
 * trial window returns 06 (Slave Device Busy) instead of a misleading echo.
 */
/** @brief MB_HR_ENABLE. */
#define MB_HR_ENABLE 0x0000u /* RW 0..2 */
/** @brief MB_HR_PERIOD. */
#define MB_HR_PERIOD 0x0001u /* RW 1..1000 ms */
/** @brief MB_HR_THRESHOLD. */
#define MB_HR_THRESHOLD 0x0002u /* RW 0..1000 */
/** @brief MB_HR_HEARTBEAT. */
#define MB_HR_HEARTBEAT 0x0003u /* RW 1..1000 ms */
/** @brief MB_HR_SCRATCH_HI. */
#define MB_HR_SCRATCH_HI 0x0004u /* RW any, 32-bit codec scratch */
/** @brief MB_HR_SCRATCH_LO. */
#define MB_HR_SCRATCH_LO 0x0005u /* RW any, 32-bit codec scratch */
/** @brief MB_HR_COUNTER_HI. */
#define MB_HR_COUNTER_HI 0x0006u /* RO 32-bit dynamic counter high */
/** @brief MB_HR_COUNTER_LO. */
#define MB_HR_COUNTER_LO 0x0007u /* RO 32-bit dynamic counter low */
/** @brief MB_HR_HOLE_FIRST. */
#define MB_HR_HOLE_FIRST 0x0008u
/** @brief MB_HR_HOLE_LAST. */
#define MB_HR_HOLE_LAST 0x000Bu
/** @brief MB_HR_STATUS_FW. */
#define MB_HR_STATUS_FW 0x000Cu /* RO firmware/stage version */
/** @brief MB_HR_STATUS_LAST_EX. */
#define MB_HR_STATUS_LAST_EX 0x000Du /* RO last exception code (0 = none) */
/** @brief MB_HR_STATUS_WRITES. */
#define MB_HR_STATUS_WRITES 0x000Eu /* RO successful write count */
/** @brief MB_HR_CMD. */
#define MB_HR_CMD 0x000Fu /* WO test command, reads as 0 */
/** @brief MB_HR_UNMAPPED_FIRST. */
#define MB_HR_UNMAPPED_FIRST 0x0010u
/** @brief MB_HR_UNMAPPED_LAST. */
#define MB_HR_UNMAPPED_LAST 0x0017u
/** @brief MB_HR_CFG_BAUD. */
#define MB_HR_CFG_BAUD 0x0018u /* RW target baud (FC06, whitelist) */
/** @brief MB_HR_CFG_UNIT. */
#define MB_HR_CFG_UNIT 0x0019u /* RW target unit id 1..247 */
/** @brief MB_HR_CFG_COMMIT. */
#define MB_HR_CFG_COMMIT 0x001Au /* WO commit magic, reads as 0 */
/** @brief MB_HR_CFG_FACTORY. */
#define MB_HR_CFG_FACTORY 0x001Bu /* WO factory magic, reads as 0 */
/** @brief MB_HR_STATUS_CFG_STATE. */
#define MB_HR_STATUS_CFG_STATE 0x001Cu /* RO 0=idle 1=trial 2=committed */
/** @brief MB_HR_STATUS_CFG_ROLLBACKS. */
#define MB_HR_STATUS_CFG_ROLLBACKS 0x001Du /* RO trial-window rollbacks */
/** @brief MB_HR_STATUS_CFG_COMMITS. */
#define MB_HR_STATUS_CFG_COMMITS 0x001Eu /* RO confirmed commits */
/** @brief MB_HR_STATUS_RST_CAUSE. */
#define MB_HR_STATUS_RST_CAUSE 0x001Fu /* RO latched RCC->CSR flags */

/** @brief MB_HR_PARAM_FIRST. */
#define MB_HR_PARAM_FIRST 0x0000u
/** @brief MB_HR_PARAM_LAST. */
#define MB_HR_PARAM_LAST 0x0005u
/** @brief MB_HR_READ_FIRST. */
#define MB_HR_READ_FIRST 0x0000u
/** @brief MB_HR_READ_LAST. */
#define MB_HR_READ_LAST 0x001Fu
/** @brief MB_HR_FW_VERSION. */
#define MB_HR_FW_VERSION 0x0600u /* Stage 6 / V1.0 */

/** @brief MB_HR_CMD_FAULT_SET. */
#define MB_HR_CMD_FAULT_SET 0x00F4u /* set device fault -> exception 04 */
/** @brief MB_HR_CMD_FAULT_CLEAR. */
#define MB_HR_CMD_FAULT_CLEAR 0x0000u /* clear the fault again */
/** @brief MB_HR_CMD_HANG. */
#define MB_HR_CMD_HANG 0x00DDu /* freeze the main loop (IWDG test) */

/** @brief MB_HR_CFG_COMMIT_MAGIC. */
#define MB_HR_CFG_COMMIT_MAGIC 0xA5C3u
/** @brief MB_HR_CFG_FACTORY_MAGIC. */
#define MB_HR_CFG_FACTORY_MAGIC 0x5AFEu
/** @brief MB_HR_CFG_BAUD_DEFAULT. */
#define MB_HR_CFG_BAUD_DEFAULT 115200u
/** @brief MB_HR_CFG_UNIT_DEFAULT. */
#define MB_HR_CFG_UNIT_DEFAULT 1u

/* HR0x18 is 16-bit, so the baud rate is carried as baud/100 (9600 -> 96,
 * 115200 -> 1152). The wire code is still checked against the whitelist. */
/** @brief MB_HR_BAUD_CODE(baud). */
#define MB_HR_BAUD_CODE(baud) ((uint16_t)((baud) / 100u))
/** @brief MB_HR_BAUD_FROM_CODE(code). */
#define MB_HR_BAUD_FROM_CODE(code) ((uint32_t)(code) * 100u)

/* Resolution of the safe-config status register. */
/** @brief MB_CFG_STATE_IDLE. */
#define MB_CFG_STATE_IDLE 0u
/** @brief MB_CFG_STATE_TRIAL. */
#define MB_CFG_STATE_TRIAL 1u
/** @brief MB_CFG_STATE_COMMITTED. */
#define MB_CFG_STATE_COMMITTED 2u

/* Latched RCC->CSR bits exposed through HR0x1F. These mirror the STM32F1
 * RCC_CSR flag positions so the value is meaningful on the wire. */
/** @brief MB_RST_PIN. */
#define MB_RST_PIN 0x00000001u /* PINRSTF */
/** @brief MB_RST_POR. */
#define MB_RST_POR 0x00000002u /* PORRSTF */
/** @brief MB_RST_SW. */
#define MB_RST_SW 0x00000004u /* SFTRSTF */
/** @brief MB_RST_IWDG. */
#define MB_RST_IWDG 0x00000008u /* IWDGRSTF */
/** @brief MB_RST_WWDG. */
#define MB_RST_WWDG 0x00000010u /* WWDGRSTF */
/** @brief MB_RST_LPWR. */
#define MB_RST_LPWR 0x00000020u /* LPWRRSTF */

/** @brief baud.
 * @param[in] baud 参数。
 * @return 执行结果。
 */
int Mb_BaudValid(uint32_t baud);

/* RTU t1.5 / t3.5 thresholds for one baud rate, in microseconds.
 *
 * 8E1 means 11 bit times per character. Up to and including 19200 bps the
 * standard derives the gaps from 1.5 and 3.5 character times; above 19200 it
 * fixes 750 us / 1750 us and this port adds one character of receiver
 * protection to each. 19200 is therefore the exact switch-over point.
 * Pure C so the host suite can pin the values used by the target port. */
/** @brief Operation.
 * @param[in] baud 参数。
 * @param[in] t15_us 参数。
 * @param[in] t35_us 参数。
 */
void Mb_TimingForBaud(uint32_t baud, uint32_t *t15_us, uint32_t *t35_us);

/** @brief MB_HR_ENABLE_MAX. */
#define MB_HR_ENABLE_MAX 2u
/** @brief MB_HR_PERIOD_MIN. */
#define MB_HR_PERIOD_MIN 1u
/** @brief MB_HR_PERIOD_MAX. */
#define MB_HR_PERIOD_MAX 1000u
/** @brief MB_HR_THRESHOLD_MAX. */
#define MB_HR_THRESHOLD_MAX 1000u
/** @brief MB_HR_HEARTBEAT_MIN. */
#define MB_HR_HEARTBEAT_MIN 1u
/** @brief MB_HR_HEARTBEAT_MAX. */
#define MB_HR_HEARTBEAT_MAX 1000u

/* Function codes */
/** @brief MB_FC_READ_COILS. */
#define MB_FC_READ_COILS 0x01u
/** @brief MB_FC_READ_DISCRETE. */
#define MB_FC_READ_DISCRETE 0x02u
/** @brief MB_FC_READ_HOLDING. */
#define MB_FC_READ_HOLDING 0x03u
/** @brief MB_FC_READ_INPUT. */
#define MB_FC_READ_INPUT 0x04u
/** @brief MB_FC_WRITE_COIL. */
#define MB_FC_WRITE_COIL 0x05u
/** @brief MB_FC_WRITE_REGISTER. */
#define MB_FC_WRITE_REGISTER 0x06u
/** @brief MB_FC_WRITE_COILS. */
#define MB_FC_WRITE_COILS 0x0Fu
/** @brief MB_FC_WRITE_REGISTERS. */
#define MB_FC_WRITE_REGISTERS 0x10u
/** @brief MB_FC_DIAGNOSTICS. */
#define MB_FC_DIAGNOSTICS 0x08u

/* FC08 diagnostics sub-functions implemented by the pure-C core. */
/** @brief MB_DIAG_RETURN_QUERY. */
#define MB_DIAG_RETURN_QUERY 0x0000u
/** @brief MB_DIAG_CLEAR_COUNTERS. */
#define MB_DIAG_CLEAR_COUNTERS 0x000Au
/** @brief MB_DIAG_BUS_MESSAGE_COUNT. */
#define MB_DIAG_BUS_MESSAGE_COUNT 0x000Bu
/** @brief MB_DIAG_BUS_COMM_ERROR_COUNT. */
#define MB_DIAG_BUS_COMM_ERROR_COUNT 0x000Cu
/** @brief MB_DIAG_BUS_EXCEPTION_COUNT. */
#define MB_DIAG_BUS_EXCEPTION_COUNT 0x000Du
/** @brief MB_DIAG_SERVER_MESSAGE_COUNT. */
#define MB_DIAG_SERVER_MESSAGE_COUNT 0x000Eu
/** @brief MB_DIAG_SERVER_NO_RESPONSE. */
#define MB_DIAG_SERVER_NO_RESPONSE 0x000Fu

/* Vendor lab extension (documented in docs/hw_verify/stage6): one request
 * returns seven 32-bit counters so a SWD capture can be compared atomically:
 * frames_rx, crc_errors, exception_replies, requests, no_response,
 * ignored_frames, broadcast_writes. */
/** @brief MB_DIAG_LAB_SNAPSHOT. */
#define MB_DIAG_LAB_SNAPSHOT 0x00F0u
/** @brief MB_DIAG_LAB_WORDS. */
#define MB_DIAG_LAB_WORDS 7u

/* Standard exception codes */
/** @brief MB_EX_NONE. */
#define MB_EX_NONE 0x00u
/** @brief MB_EX_ILLEGAL_FUNCTION. */
#define MB_EX_ILLEGAL_FUNCTION 0x01u
/** @brief MB_EX_ILLEGAL_ADDRESS. */
#define MB_EX_ILLEGAL_ADDRESS 0x02u
/** @brief MB_EX_ILLEGAL_VALUE. */
#define MB_EX_ILLEGAL_VALUE 0x03u
/** @brief MB_EX_DEVICE_FAILURE. */
#define MB_EX_DEVICE_FAILURE 0x04u
/** @brief MB_EX_ACKNOWLEDGE. */
#define MB_EX_ACKNOWLEDGE 0x05u
/** @brief MB_EX_SLAVE_BUSY. */
#define MB_EX_SLAVE_BUSY 0x06u

#ifndef BSP_MODBUS_UNIT_ID
/** @brief BSP_MODBUS_UNIT_ID. */
#define BSP_MODBUS_UNIT_ID 1u
#endif

/* ------------------------------------------------------------------------- */
/* Statistics                                                                 */
/* ------------------------------------------------------------------------- */
/*
 * Field order is frozen: the first three fields keep the historical
 * requests/responses/errors positions. New counters are only appended at the
 * tail so older sampling tooling that reads by offset keeps working.
 * requests/responses/errors describe the slave role; master counters are
 * separate and follow them.
 */
/** @brief MbStats. */
typedef struct {
    /** @brief Operation.
     */
    uint32_t requests;
    /** @brief Operation.
     */
    uint32_t responses;
    /** @brief Operation.
     */
    uint32_t errors;
    /* ---- appended after the original three fields ---- */
    /** @brief Operation.
     */
    uint32_t frames_rx; /* complete ADUs delivered to the slave parser */
    /** @brief Operation.
     */
    uint32_t crc_errors; /* slave frames rejected on CRC */
    /** @brief Operation.
     */
    uint32_t frame_errors; /* malformed/oversize/truncated slave frames */
    /** @brief Operation.
     */
    uint32_t ignored_frames; /* other unit id, broadcast read, silent drops */
    /** @brief Operation.
     */
    uint32_t broadcast_writes; /* broadcast 0x00 writes executed */
    /** @brief Operation.
     */
    uint32_t exception_replies; /* exception responses emitted */
    /** @brief Operation.
     */
    uint32_t uart_errors; /* PE/FE/NE/ORE observed by the port */
    /** @brief Operation.
     */
    uint32_t rx_overflows; /* bytes dropped because RX buffer was full */
    /** @brief Operation.
     */
    uint32_t slave_tx_drops; /* response could not be queued/sent */
    /** @brief Operation.
     */
    uint32_t master_requests; /* transactions started by the master engine */
    /** @brief exception.
     * @param[in] exception 参数。
     * @return 执行结果。
     */
    uint32_t master_ok; /* completed normal (non-exception) replies */
    /** @brief Operation.
     */
    uint32_t master_broadcasts; /* broadcasts accepted with zero reply */
    /** @brief Operation.
     */
    uint32_t master_exceptions; /* exception replies received */
    /** @brief Operation.
     */
    uint32_t master_timeouts; /* response timeout */
    /** @brief Operation.
     */
    uint32_t master_crc_errors; /* response rejected on CRC */
    /** @brief Operation.
     */
    uint32_t master_bad_frames; /* unit/FC/length/QoS mismatch */
    /** @brief Operation.
     */
    uint32_t master_tx_errors; /* transport refused/failed a send */
    /* ---- appended for the USART2 PA2/PA3 auto-direction port ---- */
    /** @brief Operation.
     */
    uint32_t port_tx_frames; /* ADUs accepted by the USART2 TX path */
    /** @brief Operation.
     */
    uint32_t t15_violations; /* inter-character gap > t1.5, frame rejected */
    /* ---- appended for Stage 4 (atomic 32-bit snapshot / byte order) ---- */
    /** @brief Operation.
     */
    uint32_t snapshot_reads; /* slave: coherent 32-bit snapshots taken */
    /** @brief Operation.
     */
    uint32_t counter_reads; /* master: HR6/HR7 pair reads in the stress loop */
    /** @brief Operation.
     */
    uint32_t torn_reads; /* master: split/non-monotonic counter observed */
    /** @brief Operation.
     */
    uint32_t counter_crossings; /* master: observed low-word carry events */
    /** @brief Operation.
     */
    uint32_t codec_roundtrips; /* master: encode->bus->decode checks passed */
    /** @brief Operation.
     */
    uint32_t codec_errors; /* master: byte-order round-trip mismatches */
    /* ---- appended for Stage 5 non-blocking scheduler ---- */
    /** @brief Operation.
     */
    uint32_t sched_polls_ok; /* periodic reads with a normal reply */
    /** @brief Operation.
     */
    uint32_t sched_polls_fail; /* periodic reads that timed out/errored */
    /** @brief Operation.
     */
    uint32_t sched_writes_ok; /* high-priority writes completed OK */
    /** @brief Operation.
     */
    uint32_t sched_writes_fail; /* high-priority writes failed */
    /** @brief Operation.
     */
    uint32_t sched_write_bypass; /* writes started while a poll was due */
    /** @brief Operation.
     */
    uint32_t sched_write_latency_last_ms; /* last enqueue->completion latency */
    /** @brief Operation.
     */
    uint32_t sched_write_latency_max_ms; /* worst enqueue->completion latency */
    /** @brief tooling.
     * @param[in] tooling 参数。
     * @return 执行结果。
     */
    uint32_t sched_write_latency_total_ms; /* sum of write latencies (avg tooling) */
    /** @brief Operation.
     */
    uint32_t sched_offline_events; /* ONLINE -> OFFLINE transitions */
    /** @brief Operation.
     */
    uint32_t sched_probe_attempts; /* backoff probes actually transmitted */
    /** @brief Operation.
     */
    uint32_t sched_probe_ok; /* probe replies accepted */
    /** @brief Operation.
     */
    uint32_t sched_probe_fail; /* probe replies timed out/rejected */
    /** @brief Operation.
     */
    uint32_t sched_restores; /* OFFLINE -> ONLINE transitions */
    /** @brief Operation.
     */
    uint32_t sched_bad_crc; /* replies rejected on bad CRC */
    /** @brief Operation.
     */
    uint32_t sched_bad_unit; /* replies rejected on wrong unit id */
    /** @brief full.
     * @param[in] full 参数。
     * @return 执行结果。
     */
    uint32_t sched_queue_drops; /* high-priority writes dropped (full) */
    /* ---- appended for Stage 6 / V1.0: FC08, safe config, IWDG, RTT ---- */
    /** @brief Operation.
     */
    uint32_t diag_clears; /* FC08 0x000A clear-counter commands */
    /** @brief Operation.
     */
    uint32_t no_response; /* valid frames answered with silence */
    /** @brief Operation.
     */
    uint32_t cfg_requests; /* safe-config change requests accepted */
    /** @brief Operation.
     */
    uint32_t cfg_commits; /* trial windows confirmed and persisted */
    /** @brief Operation.
     */
    uint32_t cfg_rollbacks; /* trial windows rolled back on timeout */
    /** @brief Operation.
     */
    uint32_t cfg_timeouts; /* rollback events caused by the window */
    /** @brief running.
     * @param[in] running 参数。
     * @return 执行结果。
     */
    uint32_t cfg_persist_errors; /* flash save failures (kept running) */
    /** @brief Operation.
     */
    uint32_t cfg_loaded; /* boot loaded a valid saved config */
    /** @brief Operation.
     */
    uint32_t rtt_samples; /* master RTT samples accumulated */
    /** @brief Operation.
     */
    uint32_t rtt_min_us; /* master RTT minimum */
    /** @brief Operation.
     */
    uint32_t rtt_max_us; /* master RTT maximum */
    /** @brief edge.
     * @param[in] edge 参数。
     * @return 执行结果。
     */
    uint32_t rtt_p50_us; /* master RTT p50 (histogram edge) */
    /** @brief edge.
     * @param[in] edge 参数。
     * @return 执行结果。
     */
    uint32_t rtt_p99_us; /* master RTT p99 (histogram edge) */
    /** @brief Operation.
     */
    uint32_t rtt_hist_overflow; /* samples above the last histogram bin */
    /** @brief Operation.
     */
    uint32_t rst_iwdg; /* last reset was IWDG */
    /** @brief Operation.
     */
    uint32_t rst_por; /* last reset was power-on */
    /** @brief Operation.
     */
    uint32_t rst_pin; /* last reset was NRST pin */
    /** @brief Operation.
     */
    uint32_t rst_sw; /* last reset was software */
    /** @brief Operation.
     */
    uint32_t rst_csr; /* raw RCC->CSR latched before RMVF */
    /** @brief Operation.
     */
    uint32_t rst_iwdg_total; /* IWDG resets counted in BKP_DR1 */
    /** @brief Operation.
     */
    uint32_t hang_injections; /* main-loop hang injections triggered */
    /** @brief off.
     * @param[in] off 参数。
     * @return 执行结果。
     */
    uint32_t wdg_nominal_ms; /* configured IWDG timeout (0 = off) */
} MbStats;

/** @brief Operation.
 */
extern volatile MbStats g_mb_stats;
/** @brief 清零总线统计计数。 */
void MbStats_Reset(void);

/* ------------------------------------------------------------------------- */
/* RTU codec                                                                  */
/* ------------------------------------------------------------------------- */
/** @brief MbAduStatus. */
typedef enum { MB_ADU_OK = 0, MB_ADU_TOO_SHORT, MB_ADU_TOO_LONG, MB_ADU_BAD_CRC } MbAduStatus;

/** @brief MbAdu. */
typedef struct {
    /** @brief Operation.
     */
    const uint8_t *data; /* PDU payload after the function code */
    /** @brief Operation.
     */
    uint16_t data_len;
    /** @brief Operation.
     */
    uint8_t unit;
    /** @brief Operation.
     */
    uint8_t fc;
} MbAdu;

/* CRC-16/MODBUS, polynomial 0xA001 reflected, init 0xFFFF. */
/** @brief Operation.
 * @param[in] data 参数。
 * @param[in] size 参数。
 * @return 执行结果。
 */
uint16_t Mb_Crc16(const uint8_t *data, size_t size);

/* Append the little-endian CRC to a unit+PDU buffer already in place.
 * Returns the total ADU length (pdu_len + 2), or 0 if pdu_len is illegal. */
/** @brief Operation.
 * @param[in] adu 参数。
 * @param[in] pdu_len 参数。
 * @return 执行结果。
 */
size_t Mb_AduFinish(uint8_t *adu, size_t pdu_len);

/* Validate length and CRC, then split unit/FC/payload. */
/** @brief Operation.
 * @param[in] adu 参数。
 * @param[in] len 参数。
 * @param[in] out 参数。
 * @return 执行结果。
 */
MbAduStatus Mb_AduParse(const uint8_t *adu, size_t len, MbAdu *out);

/* Build a 5-byte exception ADU. Returns its length (always 5). */
/** @brief Operation.
 * @param[in] adu 参数。
 * @param[in] unit 参数。
 * @param[in] fc 参数。
 * @param[in] ex 参数。
 * @return 执行结果。
 */
size_t Mb_AduException(uint8_t *adu, uint8_t unit, uint8_t fc, uint8_t ex);

/* ------------------------------------------------------------------------- */
/* Slave                                                                      */
/* ------------------------------------------------------------------------- */
/** @brief MbDevice. */
typedef struct {
    /* Map first to keep the historical SWD layout of the device image. */
    /** @brief Operation.
     */
    uint8_t coils;
    /** @brief Operation.
     */
    uint8_t discrete;
    /** @brief Operation.
     */
    uint16_t holding[MB_HOLDING_COUNT];
    /** @brief Operation.
     */
    uint16_t input[MB_INPUT_COUNT];
    /* Appended configuration. */
    /** @brief Operation.
     */
    uint8_t unit_id;
    /** @brief Operation.
     */
    uint8_t fault; /* non-zero -> valid requests answer exception 04 */
    /* Appended Stage 4 state. counter_read is optional: when set, the engine
     * calls it exactly once per request that touches HR6/HR7. The MCU port
     * implements it with a PRIMASK critical section, so a 16-bit split can
     * never mix two different 32-bit values (MB-T5). */
    /** @brief Operation.
     */
    volatile uint32_t counter;
    /** @brief counter_read.
     * @param[in] counter_read 参数。
     * @return 执行结果。
     */
    uint32_t (*counter_read)(void);
    /* Appended Stage 6 safe-config / diagnostics state. The parser only
     * records a request; the MCU device layer owns the actual port switch and
     * timeout policy so flash is never touched from an interrupt. */
    /** @brief Operation.
     */
    uint32_t cfg_baud; /* active baud; HR0x18 carries baud/100 */
    /** @brief Operation.
     */
    uint8_t cfg_state; /* MB_CFG_STATE_* */
    /** @brief Operation.
     */
    uint8_t cfg_cmd; /* pending command for the device layer */
    /** @brief Operation.
     */
    uint16_t cfg_rollbacks; /* mirrored to HR0x1D */
    /** @brief Operation.
     */
    uint16_t cfg_commits; /* mirrored to HR0x1E */
    /** @brief Operation.
     */
    uint16_t cfg_rst_cause; /* mirrored to HR0x1F */
    /** @brief Operation.
     */
    uint8_t hang_request; /* FC06 CMD=0x00DD: device layer spins */
    /** @brief Operation.
     */
    uint8_t cfg_busy; /* change pending / trial: repeat request -> 06 */
    /** @brief Operation.
     */
    uint16_t reserved; /* explicit padding: keeps the historical SWD layout */
} MbDevice;

/* Pending command codes produced by Mb_Process and consumed by the MCU
 * device layer on the next main-loop iteration. */
/** @brief MB_CFG_CMD_NONE. */
#define MB_CFG_CMD_NONE 0u
/** @brief MB_CFG_CMD_BAUD. */
#define MB_CFG_CMD_BAUD 1u
/** @brief MB_CFG_CMD_UNIT. */
#define MB_CFG_CMD_UNIT 2u
/** @brief MB_CFG_CMD_COMMIT. */
#define MB_CFG_CMD_COMMIT 3u
/** @brief MB_CFG_CMD_FACTORY. */
#define MB_CFG_CMD_FACTORY 4u

/** @brief dev.
 * @param[in] dev 参数。
 */
void Mb_Init(MbDevice *dev);
/** @brief Operation.
 * @param[in] dev 参数。
 * @param[in] unit 参数。
 */
void Mb_SetUnit(MbDevice *dev, uint8_t unit);
/** @brief Operation.
 * @param[in] dev 参数。
 * @param[in] fault 参数。
 */
void Mb_SetFault(MbDevice *dev, uint8_t fault);
/** @brief Operation.
 * @param[in] dev 参数。
 * @param[in] value 参数。
 */
void Mb_SetCounter(MbDevice *dev, uint32_t value);
/** @brief Operation.
 * @param[in] dev 参数。
 * @param[in] read 参数。
 */
void Mb_SetCounterHook(MbDevice *dev, uint32_t (*read)(void));

/*
 * Process one complete RTU ADU (CRC included). Returns the response length,
 * or 0 when the frame must be ignored (bad CRC, other unit, broadcast, or a
 * broadcast read). Writes execute before a 0 return. Multi-write requests are
 * fully validated before any map mutation.
 */
/**
 * @brief 处理一帧完整 RTU ADU
 * @param[in] dev 从站设备对象
 * @param[in] rx 接收帧缓冲区
 * @param[in] len 接收帧长度
 * @param[out] tx 响应帧缓冲区，长度至少 MB_RTU_MAX_ADU
 * @return 响应长度；0 表示忽略该帧
 */
size_t Mb_Process(MbDevice *dev, const uint8_t *rx, size_t len, uint8_t tx[MB_RTU_MAX_ADU]);

/* ------------------------------------------------------------------------- */
/* Master request engine (non-blocking, transport abstracted)                 */
/* ------------------------------------------------------------------------- */
/** @brief type. */
typedef enum {
    MB_MASTER_IDLE = 0,
    MB_MASTER_SENDING,
    MB_MASTER_WAITING,
    MB_MASTER_DONE
} MbMasterState;

/** @brief type. */
typedef enum {
    MB_MRES_OK = 0,
    MB_MRES_TIMEOUT,
    MB_MRES_CRC,
    MB_MRES_UNIT,
    MB_MRES_FC,
    MB_MRES_FRAME,
    MB_MRES_EXCEPTION,
    MB_MRES_TX,
    MB_MRES_PARAM,
    MB_MRES_BUSY
} MbMasterResult;

/*
 * Transport contract:
 *  send()     queues one ADU; returns 0 on success.
 *  tx_busy()  non-zero while the queued ADU is still shifting out.
 *  recv()     returns one complete ADU (0 when none is ready); never blocks.
 *  now_ms()   free-running millisecond clock used for the response timeout.
 *  now_us()   optional free-running microsecond clock (DWT) used for RTT.
 */
/** @brief MbTransport. */
typedef struct {
    /** @brief send.
     * @param[in] send 参数。
     * @return 执行结果。
     */
    int (*send)(void *ctx, const uint8_t *adu, size_t len);
    /** @brief tx_busy.
     * @param[in] tx_busy 参数。
     * @return 执行结果。
     */
    int (*tx_busy)(void *ctx);
    /** @brief recv.
     * @param[in] recv 参数。
     * @return 执行结果。
     */
    size_t (*recv)(void *ctx, uint8_t *buf, size_t cap);
    /** @brief now_ms.
     * @param[in] now_ms 参数。
     * @return 执行结果。
     */
    uint32_t (*now_ms)(void *ctx);
    /** @brief now_us.
     * @param[in] now_us 参数。
     * @return 执行结果。
     */
    uint32_t (*now_us)(void *ctx);
} MbTransport;

/** @brief MbMaster. */
typedef struct {
    /** @brief Operation.
     */
    uint8_t state;
    /** @brief Operation.
     */
    uint8_t result;
    /** @brief Operation.
     */
    uint8_t unit;
    /** @brief Operation.
     */
    uint8_t fc;
    /** @brief Operation.
     */
    uint8_t exception;
    /** @brief Operation.
     */
    uint8_t broadcast;
    /** @brief Operation.
     */
    uint16_t addr;
    /** @brief Operation.
     */
    uint16_t qty;
    /** @brief Operation.
     */
    uint16_t value;
    /** @brief Operation.
     */
    uint16_t adu_len;
    /** @brief Operation.
     */
    uint16_t rsp_len;
    /** @brief Operation.
     */
    uint32_t timeout_ms;
    /** @brief Operation.
     */
    uint32_t wait_start_ms;
    /** @brief Operation.
     */
    uint32_t wait_start_us;
    /** @brief Operation.
     */
    uint8_t send_started;
    /** @brief Operation.
     */
    uint8_t adu[MB_RTU_MAX_ADU];
    /** @brief Operation.
     */
    uint8_t rsp[MB_RTU_MAX_ADU];
    /** @brief Operation.
     */
    uint8_t reserved[3]; /* explicit padding to 4-byte alignment */
} MbMaster;

/** @brief m.
 * @param[in] m 参数。
 */
void MbMaster_Init(MbMaster *m);
/** @brief Operation.
 * @param[in] m 参数。
 * @param[in] timeout_ms 参数。
 */
void MbMaster_SetTimeout(MbMaster *m, uint32_t timeout_ms);
/** @brief m.
 * @param[in] m 参数。
 * @return 执行结果。
 */
int MbMaster_Busy(const MbMaster *m);
/** @brief m.
 * @param[in] m 参数。
 * @return 执行结果。
 */
int MbMaster_Result(const MbMaster *m);
/** @brief m.
 * @param[in] m 参数。
 * @return 执行结果。
 */
uint8_t MbMaster_ExceptionCode(const MbMaster *m);
/** @brief m.
 * @param[in] m 参数。
 * @return 执行结果。
 */
const uint8_t *MbMaster_Data(const MbMaster *m);
/** @brief m.
 * @param[in] m 参数。
 * @return 执行结果。
 */
uint16_t MbMaster_DataLen(const MbMaster *m);
/* Raw PDU payload starting at the function-code data (rsp+2), used by FC08
 * where there is no byte-count field at rsp[2]. */
/** @brief m.
 * @param[in] m 参数。
 * @return 执行结果。
 */
const uint8_t *MbMaster_Pdu(const MbMaster *m);
/** @brief m.
 * @param[in] m 参数。
 * @return 执行结果。
 */
uint16_t MbMaster_PduLen(const MbMaster *m);

/* Start helpers. Return 1 when the transaction was accepted, 0 otherwise. */
/** @brief Operation.
 * @param[in] m 参数。
 * @param[in] unit 参数。
 * @param[in] fc 参数。
 * @param[in] addr 参数。
 * @param[in] qty 参数。
 * @return 执行结果。
 */
int MbMaster_Read(MbMaster *m, uint8_t unit, uint8_t fc, uint16_t addr, uint16_t qty);
/** @brief Operation.
 * @param[in] m 参数。
 * @param[in] unit 参数。
 * @param[in] addr 参数。
 * @param[in] on 参数。
 * @return 执行结果。
 */
int MbMaster_WriteCoil(MbMaster *m, uint8_t unit, uint16_t addr, int on);
/** @brief Operation.
 * @param[in] m 参数。
 * @param[in] unit 参数。
 * @param[in] addr 参数。
 * @param[in] value 参数。
 * @return 执行结果。
 */
int MbMaster_WriteRegister(MbMaster *m, uint8_t unit, uint16_t addr, uint16_t value);
/** @brief Operation.
 * @return 执行结果。
 */
int MbMaster_WriteCoils(MbMaster *m, uint8_t unit, uint16_t addr, uint16_t qty,
                        const uint8_t *packed);
/** @brief Operation.
 * @return 执行结果。
 */
int MbMaster_WriteRegisters(MbMaster *m, uint8_t unit, uint16_t addr, uint16_t qty,
                            const uint16_t *values);

/* FC08 diagnostics. sub is the sub-function code; data/data_len carry the
 * echo payload (0x0000) or nothing for the counter sub-functions. */
/** @brief Operation.
 * @return 执行结果。
 */
int MbMaster_Diagnostics(MbMaster *m, uint8_t unit, uint16_t sub, const uint8_t *data,
                         uint16_t data_len);

/* Raw ADU start, for deliberate bad-CRC / malformed-frame tests.
 * expect_reply=0 marks a fire-and-forget/broadcast transaction. */
/** @brief Operation.
 * @param[in] m 参数。
 * @param[in] adu 参数。
 * @param[in] len 参数。
 * @param[in] expect_reply 参数。
 * @return 执行结果。
 */
int MbMaster_StartRaw(MbMaster *m, const uint8_t *adu, size_t len, int expect_reply);

/*
 * Advance the engine. Returns 0 while the transaction is still running and 1
 * when it completed (successfully or not); read MbMaster_Result() afterwards.
 * The call never waits for the response and never blocks on the transport.
 */
/** @brief Operation.
 * @param[in] m 参数。
 * @param[in] tr 参数。
 * @param[in] ctx 参数。
 * @return 执行结果。
 */
int MbMaster_Poll(MbMaster *m, const MbTransport *tr, void *ctx);

#endif
