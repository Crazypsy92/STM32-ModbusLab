#include "modbus_sched.h"

#include <string.h>

static const uint32_t backoff_ladder[MB_SCHED_BACKOFF_STEPS] = {
    MB_SCHED_BACKOFF_0_MS,
    MB_SCHED_BACKOFF_1_MS,
    MB_SCHED_BACKOFF_2_MS,
    MB_SCHED_BACKOFF_3_MS
};

static int time_reached(uint32_t now, uint32_t due)
{
    return (int32_t)(now - due) >= 0;
}

static MbSchedNode *node_find(MbSched *s, uint8_t unit)
{
    for (uint8_t i = 0u; i < s->node_count; ++i) {
        if (s->nodes[i].unit == unit)
            return &s->nodes[i];
    }
    return NULL;
}

static const MbSchedNode *node_find_const(const MbSched *s, uint8_t unit)
{
    for (uint8_t i = 0u; i < s->node_count; ++i) {
        if (s->nodes[i].unit == unit)
            return &s->nodes[i];
    }
    return NULL;
}

static int poll_due(const MbSched *s, const MbSchedPoll *p, uint32_t now)
{
    const MbSchedNode *n = node_find_const(s, p->unit);
    if (n != NULL && n->state == MB_NODE_OFFLINE && s->backoff_enabled)
        return time_reached(now, n->next_due_ms);
    return time_reached(now, p->next_due_ms);
}

static int any_poll_due(const MbSched *s, uint32_t now)
{
    for (uint8_t i = 0u; i < s->poll_count; ++i) {
        if (poll_due(s, &s->polls[i], now))
            return 1;
    }
    return 0;
}

static void node_link_ok(MbSched *s, MbSchedNode *n, uint32_t now, int probe)
{
    if (n == NULL)
        return;
    n->consecutive_fail = 0u;
    n->backoff_index = 0u;
    if (n->state == MB_NODE_OFFLINE) {
        n->state = MB_NODE_ONLINE;
        n->next_due_ms = now + s->poll_period_ms;
        g_mb_stats.sched_restores++;
        if (probe)
            g_mb_stats.sched_probe_ok++;
    }
}

static void node_link_fail(MbSchedNode *n, uint32_t now, int probe)
{
    if (n == NULL)
        return;
    n->fail++;
    if (n->state == MB_NODE_ONLINE) {
        n->consecutive_fail++;
        if (n->consecutive_fail >= MB_SCHED_OFFLINE_THRESHOLD) {
            n->state = MB_NODE_OFFLINE;
            n->backoff_index = 0u;
            n->next_due_ms = now + backoff_ladder[0];
            g_mb_stats.sched_offline_events++;
        }
        return;
    }
    /* Already OFFLINE: only a transmitted backoff probe advances the ladder. */
    if (probe) {
        g_mb_stats.sched_probe_fail++;
        if (n->backoff_index + 1u < MB_SCHED_BACKOFF_STEPS)
            n->backoff_index++;
        n->next_due_ms = now + backoff_ladder[n->backoff_index];
    }
}

static void complete_poll(MbSched *s, uint32_t now, uint8_t result)
{
    MbSchedPoll *p = &s->polls[s->current_poll];
    MbSchedNode *n = node_find(s, p->unit);
    int alive = (result == MB_MRES_OK || result == MB_MRES_EXCEPTION);

    p->next_due_ms = now + s->poll_period_ms;
    if (n != NULL)
        n->last_result = result;

    if (alive) {
        if (result == MB_MRES_OK) {
            g_mb_stats.sched_polls_ok++;
        } else {
            /* A valid exception frame proves the node is alive but did not
             * return usable data, so it is not a successful poll. */
            g_mb_stats.sched_polls_fail++;
        }
        if (n != NULL)
            n->ok++;
        node_link_ok(s, n, now, s->current_probe);
        return;
    }

    g_mb_stats.sched_polls_fail++;
    if (result == MB_MRES_CRC)
        g_mb_stats.sched_bad_crc++;
    else if (result == MB_MRES_UNIT)
        g_mb_stats.sched_bad_unit++;
    node_link_fail(n, now, s->current_probe);
}

static void complete_write(MbSched *s, uint32_t now, uint8_t result,
                           const MbSchedWrite *w)
{
    uint32_t latency = now - w->enqueue_ms;
    MbSchedNode *n = node_find(s, w->unit);

    g_mb_stats.sched_write_latency_last_ms = latency;
    if (latency > g_mb_stats.sched_write_latency_max_ms)
        g_mb_stats.sched_write_latency_max_ms = latency;
    g_mb_stats.sched_write_latency_total_ms += latency;

    if (result == MB_MRES_OK) {
        g_mb_stats.sched_writes_ok++;
        if (n != NULL)
            n->ok++;
        node_link_ok(s, n, now, 0);
    } else {
        g_mb_stats.sched_writes_fail++;
        if (n != NULL) {
            n->last_result = result;
            /* An exception reply is still proof of life. */
            if (result == MB_MRES_EXCEPTION) {
                n->ok++;
                node_link_ok(s, n, now, 0);
            } else {
                node_link_fail(n, now, 0);
            }
        }
    }
}

static int start_poll(MbSched *s, uint8_t index, uint32_t now)
{
    MbSchedPoll *p = &s->polls[index];
    MbSchedNode *n = node_find(s, p->unit);

    s->running = 1u;
    s->current = MB_SCHED_CUR_POLL;
    s->current_poll = index;
    s->current_probe = (uint8_t)(n != NULL && n->state == MB_NODE_OFFLINE &&
                                 s->backoff_enabled);
    if (s->current_probe)
        g_mb_stats.sched_probe_attempts++;

    if (!MbMaster_Read(s->master, p->unit, p->fc, p->addr, p->qty)) {
        s->running = 0u;
        s->current = MB_SCHED_CUR_NONE;
        complete_poll(s, now, MB_MRES_PARAM);
        return 1;
    }
    return 1;
}

static int start_write(MbSched *s, uint32_t now)
{
    MbSchedWrite w = s->writes[s->wr_head];
    int accepted = 0;

    s->wr_head = (uint8_t)((s->wr_head + 1u) % MB_SCHED_MAX_WRITES);
    s->write_count--;

    s->running = 1u;
    s->current = MB_SCHED_CUR_WRITE;
    s->current_probe = 0u;
    s->current_poll = 0u;
    s->current_enqueue_ms = w.enqueue_ms;

    switch (w.fc) {
    case MB_FC_WRITE_COIL:
        accepted = MbMaster_WriteCoil(s->master, w.unit, w.addr,
                                      w.values[0] != 0u);
        break;
    case MB_FC_WRITE_REGISTER:
        accepted = MbMaster_WriteRegister(s->master, w.unit, w.addr,
                                          w.values[0]);
        break;
    case MB_FC_WRITE_REGISTERS:
        accepted = MbMaster_WriteRegisters(s->master, w.unit, w.addr, w.qty,
                                           w.values);
        break;
    default:
        accepted = 0;
        break;
    }

    if (!accepted) {
        s->running = 0u;
        s->current = MB_SCHED_CUR_NONE;
        complete_write(s, now, MB_MRES_PARAM, &w);
    }
    return 1;
}

static int start_next(MbSched *s, uint32_t now)
{
    if (!time_reached(now, s->next_start_ms))
        return 0;

    if (s->write_count != 0u) {
        /* A control write that starts while any poll is already due is a
         * priority insertion, not just an idle-time send. */
        if (any_poll_due(s, now))
            g_mb_stats.sched_write_bypass++;
        return start_write(s, now);
    }

    for (uint8_t i = 0u; i < s->poll_count; ++i) {
        uint8_t index = (uint8_t)((s->next_poll + i) % s->poll_count);
        if (!poll_due(s, &s->polls[index], now))
            continue;
        s->next_poll = (uint8_t)((index + 1u) % s->poll_count);
        return start_poll(s, index, now);
    }
    return 0;
}

void MbSched_Init(MbSched *s, MbMaster *master, const MbTransport *transport,
                  void *ctx, uint32_t now_ms)
{
    if (s == NULL)
        return;
    memset(s, 0, sizeof(*s));
    s->master = master;
    s->transport = transport;
    s->ctx = ctx;
    s->poll_period_ms = MB_SCHED_DEFAULT_POLL_MS;
    s->frame_gap_ms = MB_SCHED_DEFAULT_FRAME_GAP_MS;
    s->next_start_ms = now_ms;
    s->backoff_enabled = 1u;
    s->enabled = 1u;
    s->last_activity_ms = now_ms;
}

void MbSched_SetPollPeriod(MbSched *s, uint32_t period_ms)
{
    if (s != NULL && period_ms != 0u)
        s->poll_period_ms = period_ms;
}

void MbSched_SetFrameGap(MbSched *s, uint32_t gap_ms)
{
    if (s != NULL)
        s->frame_gap_ms = gap_ms;
}

void MbSched_SetBackoffEnabled(MbSched *s, int enabled)
{
    if (s != NULL)
        s->backoff_enabled = (uint8_t)(enabled ? 1u : 0u);
}

void MbSched_SetEnabled(MbSched *s, int enabled)
{
    if (s != NULL)
        s->enabled = (uint8_t)(enabled ? 1u : 0u);
}

int MbSched_AddNode(MbSched *s, uint8_t unit, uint32_t now_ms)
{
    if (s == NULL || unit == 0u || unit > 247u)
        return 0;
    if (node_find(s, unit) != NULL)
        return 1;                       /* idempotent registration */
    if (s->node_count >= MB_SCHED_MAX_NODES)
        return 0;
    MbSchedNode *n = &s->nodes[s->node_count++];
    memset(n, 0, sizeof(*n));
    n->unit = unit;
    n->state = MB_NODE_ONLINE;
    n->next_due_ms = now_ms;
    return 1;
}

int MbSched_AddPoll(MbSched *s, uint8_t unit, uint8_t fc, uint16_t addr,
                    uint16_t qty, uint32_t now_ms)
{
    if (s == NULL || fc < MB_FC_READ_COILS || fc > MB_FC_READ_INPUT ||
        qty == 0u || node_find(s, unit) == NULL)
        return 0;
    if (s->poll_count >= MB_SCHED_MAX_POLLS)
        return 0;
    MbSchedPoll *p = &s->polls[s->poll_count++];
    p->unit = unit;
    p->fc = fc;
    p->addr = addr;
    p->qty = qty;
    p->next_due_ms = now_ms;
    return 1;
}

int MbSched_PostWrite(MbSched *s, uint8_t unit, uint8_t fc, uint16_t addr,
                      uint16_t qty, const uint16_t *values, uint32_t now_ms)
{
    if (s == NULL || unit > 247u || values == NULL)
        return 0;
    if (fc == MB_FC_WRITE_COIL || fc == MB_FC_WRITE_REGISTER) {
        if (qty != 1u)
            return 0;
    } else if (fc == MB_FC_WRITE_REGISTERS) {
        if (qty == 0u || qty > MB_SCHED_MAX_WRITE_REGS)
            return 0;
    } else {
        return 0;
    }
    if (s->write_count >= MB_SCHED_MAX_WRITES) {
        g_mb_stats.sched_queue_drops++;
        return 0;
    }

    MbSchedWrite *w = &s->writes[s->wr_tail];
    w->unit = unit;
    w->fc = fc;
    w->addr = addr;
    w->qty = qty;
    memset(w->values, 0, sizeof(w->values));
    for (uint16_t i = 0u; i < qty && i < MB_SCHED_MAX_WRITE_REGS; ++i)
        w->values[i] = values[i];
    w->enqueue_ms = now_ms;

    s->wr_tail = (uint8_t)((s->wr_tail + 1u) % MB_SCHED_MAX_WRITES);
    s->write_count++;
    return 1;
}

int MbSched_Poll(MbSched *s, uint32_t now_ms)
{
    int completed = 0;

    if (s == NULL || s->master == NULL || s->transport == NULL)
        return 0;

    for (unsigned guard = 0u;
         guard < (unsigned)(MB_SCHED_MAX_POLLS + MB_SCHED_MAX_WRITES + 2u);
         ++guard) {
        if (s->running) {
            if (!MbMaster_Poll(s->master, s->transport, s->ctx))
                return completed;

            uint8_t result = (uint8_t)MbMaster_Result(s->master);
            if (s->current == MB_SCHED_CUR_POLL) {
                complete_poll(s, now_ms, result);
            } else if (s->current == MB_SCHED_CUR_WRITE) {
                /* The descriptor was copied into the master when the write
                 * started; the enqueue timestamp is latched in the scheduler
                 * so latency includes the time spent waiting behind a poll. */
                MbSchedWrite w;
                memset(&w, 0, sizeof(w));
                w.unit = s->master->unit;
                w.enqueue_ms = s->current_enqueue_ms;
                complete_write(s, now_ms, result, &w);
            } else {
                /* Defensive: never leave the engine wedged. */
            }
            s->running = 0u;
            s->current = MB_SCHED_CUR_NONE;
            s->last_activity_ms = now_ms;
            s->next_start_ms = now_ms + s->frame_gap_ms;
            completed++;
        }

        if (!s->enabled)
            break;
        if (!start_next(s, now_ms))
            break;
        (void)MbMaster_Poll(s->master, s->transport, s->ctx);
    }
    return completed;
}

int MbSched_Busy(const MbSched *s)
{
    return s != NULL && s->running;
}

int MbSched_PendingWrites(const MbSched *s)
{
    return s == NULL ? 0 : (int)s->write_count;
}

const MbSchedNode *MbSched_Node(const MbSched *s, uint8_t unit)
{
    return s == NULL ? NULL : node_find_const(s, unit);
}

uint32_t MbSched_NodeOk(const MbSched *s, uint8_t unit)
{
    const MbSchedNode *n = MbSched_Node(s, unit);
    return n == NULL ? 0u : n->ok;
}

uint32_t MbSched_NodeFail(const MbSched *s, uint8_t unit)
{
    const MbSchedNode *n = MbSched_Node(s, unit);
    return n == NULL ? 0u : n->fail;
}

void MbSched_ForceNodeOnline(MbSched *s, uint8_t unit, uint32_t now_ms)
{
    if (s == NULL)
        return;
    MbSchedNode *n = node_find(s, unit);
    if (n == NULL)
        return;
    n->state = MB_NODE_ONLINE;
    n->consecutive_fail = 0u;
    n->backoff_index = 0u;
    n->next_due_ms = now_ms;
    for (uint8_t i = 0u; i < s->poll_count; ++i) {
        if (s->polls[i].unit == unit)
            s->polls[i].next_due_ms = now_ms;
    }
}
