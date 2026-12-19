/**
 * @file modbus_sched.h
 * @brief Pure-C non-blocking master scheduler for multi-drop Modbus RTU.
 *
 * The scheduler owns one MbMaster transaction engine and drives it through a
 * caller-supplied MbTransport. It adds three things the bare engine does not
 * have:
 *
 *   1. A high-priority write queue. Whenever a transaction finishes, a queued
 *      control write is started before the next periodic poll, even if that
 *      poll is already due. This is the "write priority insertion" rule.
 *   2. Per-unit health tracking. Three consecutive failed exchanges mark a
 *      node OFFLINE. Probes are then spaced 500 ms / 1 s / 2 s / 4 s (cap).
 *      A successful probe restores ONLINE and normal polling immediately.
 *   3. Strict attribution of bad replies. A CRC or unit-id mismatch is
 *      counted against the unit of the transaction that is currently in
 *      flight; it can never leak into another node's context or leave the
 *      write queue stuck.
 *
 * No STM32 header is included: the same source is compiled into the firmware
 * and the host test binary.
 */
#ifndef MODBUS_SCHED_H
#define MODBUS_SCHED_H

#include "modbus.h"

#include <stdint.h>

/** @brief MB_SCHED_MAX_NODES. */
#define MB_SCHED_MAX_NODES 8u
/** @brief MB_SCHED_MAX_POLLS. */
#define MB_SCHED_MAX_POLLS 8u
/** @brief MB_SCHED_MAX_WRITES. */
#define MB_SCHED_MAX_WRITES 8u
/** @brief MB_SCHED_MAX_WRITE_REGS. */
#define MB_SCHED_MAX_WRITE_REGS 4u
/** @brief MB_SCHED_BACKOFF_STEPS. */
#define MB_SCHED_BACKOFF_STEPS 4u

/** @brief MB_SCHED_DEFAULT_POLL_MS. */
#define MB_SCHED_DEFAULT_POLL_MS 100u
/** @brief MB_SCHED_DEFAULT_FRAME_GAP_MS. */
#define MB_SCHED_DEFAULT_FRAME_GAP_MS 2u
/** @brief MB_SCHED_BACKOFF_0_MS. */
#define MB_SCHED_BACKOFF_0_MS 500u
/** @brief MB_SCHED_BACKOFF_1_MS. */
#define MB_SCHED_BACKOFF_1_MS 1000u
/** @brief MB_SCHED_BACKOFF_2_MS. */
#define MB_SCHED_BACKOFF_2_MS 2000u
/** @brief MB_SCHED_BACKOFF_3_MS. */
#define MB_SCHED_BACKOFF_3_MS 4000u
/** @brief MB_SCHED_OFFLINE_THRESHOLD. */
#define MB_SCHED_OFFLINE_THRESHOLD 3u

/** @brief type. */
typedef enum {
    MB_NODE_ONLINE = 0, /* normal periodic polling */
    MB_NODE_OFFLINE = 1 /* backoff probing only */
} MbNodeState;

/** @brief MbSchedCurrent. */
typedef enum { MB_SCHED_CUR_NONE = 0, MB_SCHED_CUR_POLL, MB_SCHED_CUR_WRITE } MbSchedCurrent;

/** @brief MbSchedNode. */
typedef struct {
    /** @brief Operation.
     */
    uint8_t unit;
    /** @brief Operation.
     */
    uint8_t state; /* MbNodeState */
    /** @brief Operation.
     */
    uint8_t consecutive_fail;
    /** @brief Operation.
     */
    uint8_t backoff_index; /* 0..MB_SCHED_BACKOFF_STEPS-1 */
    /** @brief Operation.
     */
    uint32_t next_due_ms; /* probe deadline while OFFLINE */
    /** @brief Operation.
     */
    uint32_t ok; /* exchanges that proved the node alive */
    /** @brief TX.
     * @param[in] TX 参数。
     * @return 执行结果。
     */
    uint32_t fail; /* failed exchanges (timeout/CRC/unit/frame/TX) */
    /** @brief Operation.
     */
    uint32_t last_result; /* last MbMasterResult seen for this node */
} MbSchedNode;

/** @brief MbSchedPoll. */
typedef struct {
    /** @brief Operation.
     */
    uint32_t next_due_ms;
    /** @brief Operation.
     */
    uint16_t addr;
    /** @brief Operation.
     */
    uint16_t qty;
    /** @brief Operation.
     */
    uint8_t unit;
    /** @brief Operation.
     */
    uint8_t fc; /* FC01..FC04 only */
    /** @brief Operation.
     */
    uint8_t reserved[2];
} MbSchedPoll;

/** @brief MbSchedWrite. */
typedef struct {
    /** @brief Operation.
     */
    uint32_t enqueue_ms;
    /** @brief Operation.
     */
    uint16_t addr;
    /** @brief Operation.
     */
    uint16_t qty;
    /** @brief Operation.
     */
    uint16_t values[MB_SCHED_MAX_WRITE_REGS];
    /** @brief Operation.
     */
    uint8_t unit;
    /** @brief Operation.
     */
    uint8_t fc; /* FC05, FC06 or FC16 */
    /** @brief Operation.
     */
    uint8_t reserved[2];
} MbSchedWrite;

/** @brief MbSched. */
typedef struct {
    /** @brief Operation.
     */
    MbMaster *master;
    /** @brief Operation.
     */
    const MbTransport *transport;
    /** @brief Operation.
     */
    void *ctx;

    /** @brief Operation.
     */
    uint32_t poll_period_ms;
    /** @brief Operation.
     */
    uint32_t frame_gap_ms; /* t3.5-ish silence between scheduler frames */
    /** @brief Operation.
     */
    uint32_t next_start_ms; /* earliest time the next frame may start */
    /** @brief Operation.
     */
    uint8_t backoff_enabled; /* 1 = exponential probe spacing */
    /** @brief Operation.
     */
    uint8_t enabled; /* 0 = finish current transaction, start no more */

    /** @brief Operation.
     */
    uint8_t node_count;
    /** @brief Operation.
     */
    uint8_t poll_count;
    /** @brief Operation.
     */
    uint8_t write_count; /* queued high-priority writes */
    /** @brief Operation.
     */
    uint8_t wr_head;
    /** @brief Operation.
     */
    uint8_t wr_tail;
    /** @brief Operation.
     */
    uint8_t next_poll; /* round-robin cursor over polls */

    /** @brief Operation.
     */
    uint8_t running; /* one transaction is owned by MbMaster */
    /** @brief Operation.
     */
    uint8_t current; /* MbSchedCurrent */
    /** @brief Operation.
     */
    uint8_t current_probe; /* current transaction is an OFFLINE probe */
    /** @brief Operation.
     */
    uint8_t current_poll; /* poll table index for the current poll */

    /** @brief Operation.
     */
    uint32_t current_enqueue_ms; /* enqueue timestamp of the active write */
    /** @brief Operation.
     */
    uint32_t last_activity_ms;
    /** @brief Operation.
     */
    MbSchedNode nodes[MB_SCHED_MAX_NODES];
    /** @brief Operation.
     */
    MbSchedPoll polls[MB_SCHED_MAX_POLLS];
    /** @brief Operation.
     */
    MbSchedWrite writes[MB_SCHED_MAX_WRITES];
} MbSched;

/**
 * @brief 绑定调度器与主站引擎/传输层（调用方负责对象生命周期）
 * @param[out] s 调度器对象
 * @param[in] master 主站引擎
 * @param[in] transport 传输层
 * @param[in] ctx 回调上下文
 * @param[in] now_ms 当前毫秒时间戳
 */
void MbSched_Init(MbSched *s, MbMaster *master, const MbTransport *transport, void *ctx,
                  uint32_t now_ms);

/** @brief Operation.
 * @param[in] s 参数。
 * @param[in] period_ms 参数。
 */
void MbSched_SetPollPeriod(MbSched *s, uint32_t period_ms);
/** @brief Operation.
 * @param[in] s 参数。
 * @param[in] gap_ms 参数。
 */
void MbSched_SetFrameGap(MbSched *s, uint32_t gap_ms);
/** @brief Operation.
 * @param[in] s 参数。
 * @param[in] enabled 参数。
 */
void MbSched_SetBackoffEnabled(MbSched *s, int enabled);
/** @brief Operation.
 * @param[in] s 参数。
 * @param[in] enabled 参数。
 */
void MbSched_SetEnabled(MbSched *s, int enabled);

/* Register a slave. Returns 1 on success, 0 if the table is full/invalid. */
/** @brief Operation.
 * @param[in] s 参数。
 * @param[in] unit 参数。
 * @param[in] now_ms 参数。
 * @return 执行结果。
 */
int MbSched_AddNode(MbSched *s, uint8_t unit, uint32_t now_ms);

/* Register one periodic read entry. unit must already be a registered node.
 * The first read is due at now_ms. */
/** @brief Operation.
 * @return 执行结果。
 */
int MbSched_AddPoll(MbSched *s, uint8_t unit, uint8_t fc, uint16_t addr, uint16_t qty,
                    uint32_t now_ms);

/* Queue a high-priority write. Supported: FC05 (qty=1, values[0]=0/1),
 * FC06 (qty=1), FC16 (qty=1..MB_SCHED_MAX_WRITE_REGS). unit 0 (broadcast)
 * is allowed. Returns 1 when queued, 0 when rejected or the queue is full
 * (g_mb_stats.sched_queue_drops is incremented on a full queue). */
/** @brief Operation.
 * @return 执行结果。
 */
int MbSched_PostWrite(MbSched *s, uint8_t unit, uint8_t fc, uint16_t addr, uint16_t qty,
                      const uint16_t *values, uint32_t now_ms);

/* Pump the state machine. Never blocks. Returns the number of transactions
 * completed during this call (0 or more). */
/** @brief Operation.
 * @param[in] s 参数。
 * @param[in] now_ms 参数。
 * @return 执行结果。
 */
int MbSched_Poll(MbSched *s, uint32_t now_ms);

/** @brief s.
 * @param[in] s 参数。
 * @return 执行结果。
 */
int MbSched_Busy(const MbSched *s);
/** @brief s.
 * @param[in] s 参数。
 * @return 执行结果。
 */
int MbSched_PendingWrites(const MbSched *s);

/** @brief Operation.
 * @param[in] s 参数。
 * @param[in] unit 参数。
 * @return 执行结果。
 */
const MbSchedNode *MbSched_Node(const MbSched *s, uint8_t unit);
/** @brief Operation.
 * @param[in] s 参数。
 * @param[in] unit 参数。
 * @return 执行结果。
 */
uint32_t MbSched_NodeOk(const MbSched *s, uint8_t unit);
/** @brief Operation.
 * @param[in] s 参数。
 * @param[in] unit 参数。
 * @return 执行结果。
 */
uint32_t MbSched_NodeFail(const MbSched *s, uint8_t unit);

/* Lab hook: force a node back to ONLINE and make its polls due immediately.
 * Used by the Stage 5 experiment to isolate bad-CRC from wrong-unit phases on
 * the same physical node without waiting for a 4 s backoff slot. */
/** @brief Operation.
 * @param[in] s 参数。
 * @param[in] unit 参数。
 * @param[in] now_ms 参数。
 */
void MbSched_ForceNodeOnline(MbSched *s, uint8_t unit, uint32_t now_ms);

#endif /* MODBUS_SCHED_H */
