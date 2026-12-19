/**
 * @file modbus_param.h
 * @brief Pure-C safe parameter-change guard: pre-commit, trial window, rollback.
 *
 * A slave never switches its baud rate or unit id unconditionally. The master
 * writes HR0x18 (baud) or HR0x19 (unit id); the slave replies first, then asks
 * this guard to apply the new parameters and starts a trial window (default
 * 7 s). Two outcomes:
 *
 *   - The master sends the commit magic (HR0x1A = 0xA5C3) at the new
 *     parameters inside the window: the guard enters COMMITTED and asks the
 *     caller to persist the configuration to flash.
 *   - Nothing arrives before the deadline: the guard re-applies the previous
 *     parameters, so the old bus configuration recovers automatically.
 *
 * The guard is pure C. The caller supplies apply() and persist() callbacks;
 * persist() is expected to run in main-loop context, never in an ISR.
 */
#ifndef MODBUS_PARAM_H
#define MODBUS_PARAM_H

#include <stdint.h>

/** @brief MB_PARAM_TRIAL_MS_DEFAULT. */
#define MB_PARAM_TRIAL_MS_DEFAULT 7000u
/** @brief MB_PARAM_TRIAL_MS_MIN. */
#define MB_PARAM_TRIAL_MS_MIN 5000u
/** @brief MB_PARAM_TRIAL_MS_MAX. */
#define MB_PARAM_TRIAL_MS_MAX 10000u

/** @brief type. */
typedef enum {
    MB_PARAM_IDLE = 0,
    MB_PARAM_PENDING = 1,  /* request accepted, waiting for the reply TX */
    MB_PARAM_TRIAL = 2,    /* new parameters active, confirm window open */
    MB_PARAM_COMMITTED = 3 /* confirmed and (asked to be) persisted */
} MbParamState;

/** @brief MbParam. */
typedef struct {
    /** @brief Operation.
     */
    uint32_t active_baud;
    /** @brief Operation.
     */
    uint32_t previous_baud;
    /** @brief Operation.
     */
    uint32_t target_baud;
    /** @brief Operation.
     */
    uint32_t trial_ms;
    /** @brief Operation.
     */
    uint32_t deadline_ms;

    /** @brief Operation.
     */
    uint32_t trials;
    /** @brief Operation.
     */
    uint32_t commits;
    /** @brief Operation.
     */
    uint32_t rollbacks;
    /** @brief Operation.
     */
    uint32_t timeouts;
    /** @brief Operation.
     */
    uint32_t rejects;
    /** @brief Operation.
     */
    uint32_t apply_errors;
    /** @brief Operation.
     */
    uint32_t persist_errors;

    /** @brief apply.
     * @param[in] apply 参数。
     * @return 执行结果。
     */
    int (*apply)(void *ctx, uint8_t unit, uint32_t baud);
    /** @brief persist.
     * @param[in] persist 参数。
     * @return 执行结果。
     */
    int (*persist)(void *ctx, uint8_t unit, uint32_t baud);
    /** @brief Operation.
     */
    void *ctx;

    /** @brief Operation.
     */
    uint8_t state;
    /** @brief Operation.
     */
    uint8_t active_unit;
    /** @brief Operation.
     */
    uint8_t previous_unit;
    /** @brief Operation.
     */
    uint8_t target_unit;
    /** @brief Operation.
     */
    uint8_t persist_pending;
    /** @brief Operation.
     */
    uint8_t factory_pending;
    /** @brief Operation.
     */
    uint8_t reserved[2]; /* explicit padding to 4-byte alignment */
} MbParam;

/**
 * @brief 初始化参数状态机
 * @param[out] p 参数状态对象
 * @param[in] unit 目标从站地址
 * @param[in] baud 目标波特率
 * @param[in] trial_ms 试运行窗口（ms）
 * @param[in] apply 应用回调
 * @param[in] persist 持久化回调
 * @param[in] ctx 回调上下文
 */
void MbParam_Init(MbParam *p, uint8_t unit, uint32_t baud, uint32_t trial_ms,
                  int (*apply)(void *, uint8_t, uint32_t),
                  int (*persist)(void *, uint8_t, uint32_t), void *ctx);

/* Ask for a new target. Allowed from IDLE or COMMITTED, one request at a time.
 * The new parameters are not applied until MbParam_ApplyPending() is called
 * after the confirm/echo response has left the UART. */
/** @brief Operation.
 * @param[in] p 参数。
 * @param[in] unit 参数。
 * @param[in] baud 参数。
 * @return 执行结果。
 */
int MbParam_Request(MbParam *p, uint8_t unit, uint32_t baud);

/* Request the compile-time defaults through the same trial path. */
/** @brief Operation.
 * @param[in] p 参数。
 * @param[in] default_unit 参数。
 * @param[in] default_baud 参数。
 * @return 执行结果。
 */
int MbParam_Factory(MbParam *p, uint8_t default_unit, uint32_t default_baud);

/* Apply the pending target when the port is idle. Returns 1 if applied. */
/** @brief Operation.
 * @param[in] p 参数。
 * @param[in] now_ms 参数。
 * @return 执行结果。
 */
int MbParam_ApplyPending(MbParam *p, uint32_t now_ms);

/* Must be called at the new parameters, inside the window. */
/** @brief Operation.
 * @param[in] p 参数。
 * @param[in] now_ms 参数。
 * @return 执行结果。
 */
int MbParam_Confirm(MbParam *p, uint32_t now_ms);

/* Main-loop tick: roll back an expired trial, then run a pending persist. */
/** @brief Operation.
 * @param[in] p 参数。
 * @param[in] now_ms 参数。
 */
void MbParam_Tick(MbParam *p, uint32_t now_ms);

/** @brief p.
 * @param[in] p 参数。
 * @return 执行结果。
 */
int MbParam_IsTrial(const MbParam *p);
/** @brief p.
 * @param[in] p 参数。
 * @return 执行结果。
 */
int MbParam_PendingApply(const MbParam *p);
/** @brief p.
 * @param[in] p 参数。
 * @return 执行结果。
 */
int MbParam_FactoryPending(const MbParam *p);

#endif /* MODBUS_PARAM_H */
