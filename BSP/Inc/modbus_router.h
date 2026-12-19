/**
 * @file modbus_router.h
 * @brief Pure-C 4-logical-slave router used by the Stage 5 slave profile.
 *
 * One physical STM32F103C8T6 answers four Modbus unit ids on the same USART2
 * RS485 port. Each node owns an independent MbDevice register map, so writes
 * to one node never touch another node's map.
 *
 * Behaviour injection (all pure data, no STM32 dependency):
 *   node 0x01 : healthy, normal latency.
 *   node 0x02 : optional response delay (e.g. 30/60 ms) and optional
 *               "slave device busy" exception 0x06 every Nth request.
 *   node 0x03 : online / fully silent (simulated power or wire loss).
 *   node 0x04 : optional bad-CRC reply or valid wrong-unit reply, used to
 *               prove the master rejects malformed frames without cross-talk.
 *
 * Broadcast (unit 0) writes execute on every online node with zero reply.
 */
#ifndef MODBUS_ROUTER_H
#define MODBUS_ROUTER_H

#include "modbus.h"

#include <stdint.h>

/** @brief MB_RTR_NODES. */
#define MB_RTR_NODES 4u
/** @brief MB_RTR_NODE_NONE. */
#define MB_RTR_NODE_NONE 0xFFu
/** @brief MB_RTR_DEFAULT_WRONG_UNIT. */
#define MB_RTR_DEFAULT_WRONG_UNIT 1u

/* Vendor control register, written with an FC06 broadcast to unit 0. The
 * router consumes it before node dispatch, so no node map is touched. */
/** @brief MB_RTR_CMD_REG. */
#define MB_RTR_CMD_REG 0x00F0u
/** @brief MB_RTR_CMD_RESET. */
#define MB_RTR_CMD_RESET 0x00FFu
/** @brief MB_RTR_CMD_NODE3_OFFLINE. */
#define MB_RTR_CMD_NODE3_OFFLINE 0x0001u
/** @brief MB_RTR_CMD_NODE3_ONLINE. */
#define MB_RTR_CMD_NODE3_ONLINE 0x0002u
/** @brief MB_RTR_CMD_N2_DELAY_0. */
#define MB_RTR_CMD_N2_DELAY_0 0x0010u
/** @brief MB_RTR_CMD_N2_DELAY_30. */
#define MB_RTR_CMD_N2_DELAY_30 0x0011u
/** @brief MB_RTR_CMD_N2_DELAY_60. */
#define MB_RTR_CMD_N2_DELAY_60 0x0012u
/** @brief MB_RTR_CMD_N2_BUSY_OFF. */
#define MB_RTR_CMD_N2_BUSY_OFF 0x0020u
/** @brief MB_RTR_CMD_N2_BUSY_4. */
#define MB_RTR_CMD_N2_BUSY_4 0x0021u
/** @brief MB_RTR_CMD_N4_CLEAN. */
#define MB_RTR_CMD_N4_CLEAN 0x0030u
/** @brief MB_RTR_CMD_N4_BAD_CRC. */
#define MB_RTR_CMD_N4_BAD_CRC 0x0031u
/** @brief MB_RTR_CMD_N4_WRONG_UNIT. */
#define MB_RTR_CMD_N4_WRONG_UNIT 0x0032u
/** @brief MB_RTR_CMD_N4_BOTH. */
#define MB_RTR_CMD_N4_BOTH 0x0033u

/* Volatile so SWD/JTAG can change the lab knobs while the firmware runs.
 * The pure router only reads this structure. */
/** @brief MbRouterConfig. */
typedef struct {
    /** @brief Operation.
     */
    uint32_t node2_delay_ms;
    /** @brief Operation.
     */
    uint32_t node2_busy_every; /* 0 = never, N = every Nth request */
    /** @brief Operation.
     */
    uint32_t node3_online; /* 0 = silent offline */
    /** @brief Operation.
     */
    uint32_t node4_bad_crc; /* 1 = corrupt the reply CRC */
    /** @brief Operation.
     */
    uint32_t node4_wrong_unit; /* 1 = answer with a valid other unit */
    /** @brief Operation.
     */
    uint32_t node4_wrong_unit_id; /* default MB_RTR_DEFAULT_WRONG_UNIT */
} MbRouterConfig;

/** @brief MbRouterReply. */
typedef struct {
    /** @brief immediately.
     * @param[in] immediately 参数。
     * @return 执行结果。
     */
    uint16_t delay_ms; /* requested reply delay (0 = send immediately) */
    /** @brief Operation.
     */
    uint16_t len;
    /** @brief broadcast.
     * @param[in] broadcast 参数。
     * @return 执行结果。
     */
    uint8_t silent; /* complete silence (offline node or broadcast) */
    /** @brief Operation.
     */
    uint8_t bad_crc; /* reply was deliberately corrupted */
    /** @brief Operation.
     */
    uint8_t wrong_unit; /* reply carries a different, CRC-valid unit id */
    /** @brief Operation.
     */
    uint8_t busy; /* reply is exception 0x06 */
    /** @brief Operation.
     */
    uint8_t node; /* 0..3, or MB_RTR_NODE_NONE */
    /** @brief Operation.
     */
    uint8_t reserved[1];
} MbRouterReply;

/** @brief MbRouter. */
typedef struct {
    /** @brief Operation.
     */
    MbDevice dev[MB_RTR_NODES];
    /** @brief Operation.
     */
    uint8_t units[MB_RTR_NODES];
    /** @brief Operation.
     */
    uint32_t rx_count[MB_RTR_NODES];
    /** @brief Operation.
     */
    uint32_t rsp_count[MB_RTR_NODES];
    /** @brief Operation.
     */
    uint32_t silent_count[MB_RTR_NODES];
    /** @brief Operation.
     */
    uint32_t busy_count;
    /** @brief Operation.
     */
    uint32_t bad_crc_count;
    /** @brief Operation.
     */
    uint32_t wrong_unit_count;
    /** @brief Operation.
     */
    uint32_t delayed_count;
    /** @brief Operation.
     */
    uint32_t cmd_count;
    /** @brief Operation.
     */
    uint32_t unknown_unit_count;
    /** @brief Operation.
     */
    uint32_t node2_seq;
} MbRouter;

/**
 * @brief 初始化多从站路由器
 * @param[out] r 路由器对象
 * @param[in] units 各逻辑节点地址表，长度 MB_RTR_NODES
 */
void MbRouter_Init(MbRouter *r, const uint8_t units[MB_RTR_NODES]);
/** @brief cfg.
 * @param[in] cfg 参数。
 */
void MbRouter_DefaultConfig(volatile MbRouterConfig *cfg);

/* Route one complete RTU ADU. Returns the response length, or 0 when the
 * frame must stay silent. reply (optional) describes the injection that was
 * applied so the firmware can schedule a delayed send or send a corrupt ADU. */
/** @brief Operation.
 * @return 执行结果。
 */
size_t MbRouter_Process(MbRouter *r, const volatile MbRouterConfig *cfg, const uint8_t *rx,
                        size_t len, uint8_t tx[MB_RTU_MAX_ADU], MbRouterReply *reply);

/* Consume a vendor control frame (FC06 / MB_RTR_CMD_REG).
 *
 * Broadcast (unit 0): applies the command, returns 1 with *out_len = 0.
 * Unicast (unit 1..4): applies the command, builds a normal FC06 echo in tx
 * and returns 1 with *out_len = 8. This is the reliable control path: the
 * master can wait for a real response instead of firing a broadcast burst.
 * Returns 0 when the frame is not a control frame.
 * Unrecognised command values are consumed and counted as errors. */
/** @brief Operation.
 * @return 执行结果。
 */
int MbRouter_ControlFrame(MbRouter *r, volatile MbRouterConfig *cfg, const uint8_t *rx, size_t len,
                          uint8_t tx[MB_RTU_MAX_ADU], size_t *out_len);

/* Pure command application, exposed so host tests can drive the same state. */
/** @brief Operation.
 * @param[in] r 参数。
 * @param[in] cfg 参数。
 * @param[in] cmd 参数。
 * @return 执行结果。
 */
int MbRouter_Command(MbRouter *r, volatile MbRouterConfig *cfg, uint16_t cmd);

#endif /* MODBUS_ROUTER_H */
