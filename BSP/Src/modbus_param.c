#include <stddef.h>
#include "modbus_param.h"

static int time_reached(uint32_t now, uint32_t deadline)
{
    return (int32_t)(now - deadline) >= 0;
}

static int params_equal(uint8_t u1, uint32_t b1, uint8_t u2, uint32_t b2)
{
    return u1 == u2 && b1 == b2;
}

void MbParam_Init(MbParam *p, uint8_t unit, uint32_t baud, uint32_t trial_ms,
                  int (*apply)(void *, uint8_t, uint32_t),
                  int (*persist)(void *, uint8_t, uint32_t), void *ctx)
{
    if (p == NULL)
        return;
    p->state = MB_PARAM_IDLE;
    p->active_unit = unit;
    p->previous_unit = unit;
    p->target_unit = unit;
    p->active_baud = baud;
    p->previous_baud = baud;
    p->target_baud = baud;
    p->trial_ms = trial_ms;
    p->deadline_ms = 0u;
    p->persist_pending = 0u;
    p->factory_pending = 0u;
    p->trials = 0u;
    p->commits = 0u;
    p->rollbacks = 0u;
    p->timeouts = 0u;
    p->rejects = 0u;
    p->apply_errors = 0u;
    p->persist_errors = 0u;
    p->apply = apply;
    p->persist = persist;
    p->ctx = ctx;
}

int MbParam_Request(MbParam *p, uint8_t unit, uint32_t baud)
{
    if (p == NULL || unit < 1u || unit > 247u ||
        (p->state != MB_PARAM_IDLE && p->state != MB_PARAM_COMMITTED)) {
        if (p != NULL)
            p->rejects++;
        return 0;
    }
    if (params_equal(unit, baud, p->active_unit, p->active_baud)) {
        p->rejects++;               /* no-op request is not a trial */
        return 0;
    }
    p->previous_unit = p->active_unit;
    p->previous_baud = p->active_baud;
    p->target_unit = unit;
    p->target_baud = baud;
    p->factory_pending = 0u;
    p->persist_pending = 0u;
    p->state = MB_PARAM_PENDING;
    return 1;
}

int MbParam_Factory(MbParam *p, uint8_t default_unit, uint32_t default_baud)
{
    if (p == NULL ||
        (p->state != MB_PARAM_IDLE && p->state != MB_PARAM_COMMITTED)) {
        if (p != NULL)
            p->rejects++;
        return 0;
    }
    p->previous_unit = p->active_unit;
    p->previous_baud = p->active_baud;
    p->target_unit = default_unit;
    p->target_baud = default_baud;
    p->factory_pending = 1u;
    p->persist_pending = 0u;
    p->state = MB_PARAM_PENDING;
    return 1;
}

int MbParam_ApplyPending(MbParam *p, uint32_t now_ms)
{
    if (p == NULL || p->state != MB_PARAM_PENDING)
        return 0;
    if (p->apply == NULL || !p->apply(p->ctx, p->target_unit, p->target_baud)) {
        p->apply_errors++;
        return 0;                   /* port busy: retry on the next tick */
    }
    p->active_unit = p->target_unit;
    p->active_baud = p->target_baud;
    p->deadline_ms = now_ms + p->trial_ms;
    p->state = MB_PARAM_TRIAL;
    p->trials++;
    return 1;
}

int MbParam_Confirm(MbParam *p, uint32_t now_ms)
{
    (void)now_ms;
    if (p == NULL || p->state != MB_PARAM_TRIAL) {
        if (p != NULL)
            p->rejects++;
        return 0;
    }
    p->state = MB_PARAM_COMMITTED;
    p->commits++;
    p->persist_pending = 1u;
    return 1;
}

void MbParam_Tick(MbParam *p, uint32_t now_ms)
{
    if (p == NULL)
        return;

    if (p->state == MB_PARAM_TRIAL && time_reached(now_ms, p->deadline_ms)) {
        int ok = (p->apply != NULL) &&
                 p->apply(p->ctx, p->previous_unit, p->previous_baud);
        if (ok) {
            p->active_unit = p->previous_unit;
            p->active_baud = p->previous_baud;
            p->state = MB_PARAM_IDLE;
            p->rollbacks++;
            p->timeouts++;
            p->persist_pending = 0u;
            p->factory_pending = 0u;
        } else {
            p->apply_errors++;
        }
        return;
    }

    if (p->persist_pending && p->state == MB_PARAM_COMMITTED) {
        p->persist_pending = 0u;
        if (p->persist == NULL) {
            p->persist_errors++;
        } else if (!p->persist(p->ctx, p->active_unit, p->active_baud)) {
            p->persist_errors++;
        }
        p->factory_pending = 0u;
    }
}

int MbParam_IsTrial(const MbParam *p)
{
    return p != NULL && p->state == MB_PARAM_TRIAL;
}

int MbParam_PendingApply(const MbParam *p)
{
    return p != NULL && p->state == MB_PARAM_PENDING;
}

int MbParam_FactoryPending(const MbParam *p)
{
    return p != NULL && p->factory_pending != 0u;
}
