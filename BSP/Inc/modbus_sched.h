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

#define MB_SCHED_MAX_NODES       8u
#define MB_SCHED_MAX_POLLS       8u
#define MB_SCHED_MAX_WRITES      8u
#define MB_SCHED_MAX_WRITE_REGS  4u
#define MB_SCHED_BACKOFF_STEPS   4u

#define MB_SCHED_DEFAULT_POLL_MS       100u
#define MB_SCHED_DEFAULT_FRAME_GAP_MS     2u
#define MB_SCHED_BACKOFF_0_MS          500u
#define MB_SCHED_BACKOFF_1_MS         1000u
#define MB_SCHED_BACKOFF_2_MS         2000u
#define MB_SCHED_BACKOFF_3_MS         4000u
#define MB_SCHED_OFFLINE_THRESHOLD       3u

typedef enum {
    MB_NODE_ONLINE = 0,   /* normal periodic polling */
    MB_NODE_OFFLINE = 1   /* backoff probing only */
} MbNodeState;

typedef enum {
    MB_SCHED_CUR_NONE = 0,
    MB_SCHED_CUR_POLL,
    MB_SCHED_CUR_WRITE
} MbSchedCurrent;

typedef struct {
    uint8_t unit;
    uint8_t state;              /* MbNodeState */
    uint8_t consecutive_fail;
    uint8_t backoff_index;      /* 0..MB_SCHED_BACKOFF_STEPS-1 */
    uint32_t next_due_ms;       /* probe deadline while OFFLINE */
    uint32_t ok;                /* exchanges that proved the node alive */
    uint32_t fail;              /* failed exchanges (timeout/CRC/unit/frame/TX) */
    uint32_t last_result;       /* last MbMasterResult seen for this node */
} MbSchedNode;

typedef struct {
    uint8_t unit;
    uint8_t fc;                 /* FC01..FC04 only */
    uint16_t addr;
    uint16_t qty;
    uint32_t next_due_ms;
} MbSchedPoll;

typedef struct {
    uint8_t unit;
    uint8_t fc;                 /* FC05, FC06 or FC16 */
    uint16_t addr;
    uint16_t qty;
    uint16_t values[MB_SCHED_MAX_WRITE_REGS];
    uint32_t enqueue_ms;
} MbSchedWrite;

typedef struct {
    MbMaster *master;
    const MbTransport *transport;
    void *ctx;

    uint32_t poll_period_ms;
    uint32_t frame_gap_ms;      /* t3.5-ish silence between scheduler frames */
    uint32_t next_start_ms;     /* earliest time the next frame may start */
    uint8_t backoff_enabled;    /* 1 = exponential probe spacing */
    uint8_t enabled;            /* 0 = finish current transaction, start no more */

    uint8_t node_count;
    uint8_t poll_count;
    uint8_t write_count;        /* queued high-priority writes */
    uint8_t wr_head;
    uint8_t wr_tail;
    uint8_t next_poll;          /* round-robin cursor over polls */

    uint8_t running;            /* one transaction is owned by MbMaster */
    uint8_t current;            /* MbSchedCurrent */
    uint8_t current_probe;      /* current transaction is an OFFLINE probe */
    uint8_t current_poll;       /* poll table index for the current poll */

    uint32_t current_enqueue_ms;/* enqueue timestamp of the active write */
    uint32_t last_activity_ms;
    MbSchedNode nodes[MB_SCHED_MAX_NODES];
    MbSchedPoll polls[MB_SCHED_MAX_POLLS];
    MbSchedWrite writes[MB_SCHED_MAX_WRITES];
} MbSched;

/* Bind a scheduler to a master engine and transport. The caller keeps all
 * three objects alive; no dynamic allocation is performed. */
void MbSched_Init(MbSched *s, MbMaster *master, const MbTransport *transport,
                  void *ctx, uint32_t now_ms);

void MbSched_SetPollPeriod(MbSched *s, uint32_t period_ms);
void MbSched_SetFrameGap(MbSched *s, uint32_t gap_ms);
void MbSched_SetBackoffEnabled(MbSched *s, int enabled);
void MbSched_SetEnabled(MbSched *s, int enabled);

/* Register a slave. Returns 1 on success, 0 if the table is full/invalid. */
int MbSched_AddNode(MbSched *s, uint8_t unit, uint32_t now_ms);

/* Register one periodic read entry. unit must already be a registered node.
 * The first read is due at now_ms. */
int MbSched_AddPoll(MbSched *s, uint8_t unit, uint8_t fc, uint16_t addr,
                    uint16_t qty, uint32_t now_ms);

/* Queue a high-priority write. Supported: FC05 (qty=1, values[0]=0/1),
 * FC06 (qty=1), FC16 (qty=1..MB_SCHED_MAX_WRITE_REGS). unit 0 (broadcast)
 * is allowed. Returns 1 when queued, 0 when rejected or the queue is full
 * (g_mb_stats.sched_queue_drops is incremented on a full queue). */
int MbSched_PostWrite(MbSched *s, uint8_t unit, uint8_t fc, uint16_t addr,
                      uint16_t qty, const uint16_t *values, uint32_t now_ms);

/* Pump the state machine. Never blocks. Returns the number of transactions
 * completed during this call (0 or more). */
int MbSched_Poll(MbSched *s, uint32_t now_ms);

int MbSched_Busy(const MbSched *s);
int MbSched_PendingWrites(const MbSched *s);

const MbSchedNode *MbSched_Node(const MbSched *s, uint8_t unit);
uint32_t MbSched_NodeOk(const MbSched *s, uint8_t unit);
uint32_t MbSched_NodeFail(const MbSched *s, uint8_t unit);

/* Lab hook: force a node back to ONLINE and make its polls due immediately.
 * Used by the Stage 5 experiment to isolate bad-CRC from wrong-unit phases on
 * the same physical node without waiting for a 4 s backoff slot. */
void MbSched_ForceNodeOnline(MbSched *s, uint8_t unit, uint32_t now_ms);

#endif /* MODBUS_SCHED_H */
