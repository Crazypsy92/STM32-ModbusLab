/**
 * @file modbus_regmap_gen.h
 * @brief AUTO-GENERATED from tools/regmap.json. Do not edit by hand.
 *
 * Regenerate with: python3 tools/regmap_gen.py
 * Verify with:     python3 tools/regmap_gen.py --check
 */
#ifndef MODBUS_REGMAP_GEN_H
#define MODBUS_REGMAP_GEN_H

/** @brief MB_RMAP_VERSION. */
#define MB_RMAP_VERSION "V1.0-RC"
/** @brief MB_RMAP_DEFAULT_UNIT. */
#define MB_RMAP_DEFAULT_UNIT 1u
/** @brief MB_RMAP_DEFAULT_BAUD. */
#define MB_RMAP_DEFAULT_BAUD 115200u
/** @brief MB_RMAP_FW_VERSION. */
#define MB_RMAP_FW_VERSION 0x0600u

/** @brief MB_RMAP_COIL_COUNT. */
#define MB_RMAP_COIL_COUNT 8u
/** @brief MB_RMAP_DI_COUNT. */
#define MB_RMAP_DI_COUNT 4u
/** @brief MB_RMAP_INPUT_COUNT. */
#define MB_RMAP_INPUT_COUNT 8u
/** @brief MB_RMAP_HOLDING_COUNT. */
#define MB_RMAP_HOLDING_COUNT 32u

/* Holding-register addresses and range boundaries. */
/** @brief MB_RMAP_HR_ENABLE. */
#define MB_RMAP_HR_ENABLE 0x0000u
/** @brief MB_RMAP_HR_PERIOD. */
#define MB_RMAP_HR_PERIOD 0x0001u
/** @brief MB_RMAP_HR_THRESHOLD. */
#define MB_RMAP_HR_THRESHOLD 0x0002u
/** @brief MB_RMAP_HR_HEARTBEAT. */
#define MB_RMAP_HR_HEARTBEAT 0x0003u
/** @brief MB_RMAP_HR_SCRATCH_HI. */
#define MB_RMAP_HR_SCRATCH_HI 0x0004u
/** @brief MB_RMAP_HR_SCRATCH_LO. */
#define MB_RMAP_HR_SCRATCH_LO 0x0005u
/** @brief MB_RMAP_HR_COUNTER_HI. */
#define MB_RMAP_HR_COUNTER_HI 0x0006u
/** @brief MB_RMAP_HR_COUNTER_LO. */
#define MB_RMAP_HR_COUNTER_LO 0x0007u
/** @brief MB_RMAP_HR_STATUS_FW. */
#define MB_RMAP_HR_STATUS_FW 0x000Cu
/** @brief MB_RMAP_HR_STATUS_LAST_EX. */
#define MB_RMAP_HR_STATUS_LAST_EX 0x000Du
/** @brief MB_RMAP_HR_STATUS_WRITES. */
#define MB_RMAP_HR_STATUS_WRITES 0x000Eu
/** @brief MB_RMAP_HR_CMD. */
#define MB_RMAP_HR_CMD 0x000Fu
/** @brief MB_RMAP_HR_CFG_BAUD. */
#define MB_RMAP_HR_CFG_BAUD 0x0018u
/** @brief MB_RMAP_HR_CFG_UNIT. */
#define MB_RMAP_HR_CFG_UNIT 0x0019u
/** @brief MB_RMAP_HR_CFG_COMMIT. */
#define MB_RMAP_HR_CFG_COMMIT 0x001Au
/** @brief MB_RMAP_HR_CFG_FACTORY. */
#define MB_RMAP_HR_CFG_FACTORY 0x001Bu
/** @brief MB_RMAP_HR_STATUS_CFG_STATE. */
#define MB_RMAP_HR_STATUS_CFG_STATE 0x001Cu
/** @brief MB_RMAP_HR_STATUS_CFG_ROLLBACKS. */
#define MB_RMAP_HR_STATUS_CFG_ROLLBACKS 0x001Du
/** @brief MB_RMAP_HR_STATUS_CFG_COMMITS. */
#define MB_RMAP_HR_STATUS_CFG_COMMITS 0x001Eu
/** @brief MB_RMAP_HR_STATUS_RST_CAUSE. */
#define MB_RMAP_HR_STATUS_RST_CAUSE 0x001Fu
/** @brief MB_RMAP_HR_PARAM_FIRST. */
#define MB_RMAP_HR_PARAM_FIRST 0x0000u
/** @brief MB_RMAP_HR_PARAM_LAST. */
#define MB_RMAP_HR_PARAM_LAST 0x0005u
/** @brief MB_RMAP_HR_READ_FIRST. */
#define MB_RMAP_HR_READ_FIRST 0x0000u
/** @brief MB_RMAP_HR_READ_LAST. */
#define MB_RMAP_HR_READ_LAST 0x001Fu
/** @brief MB_RMAP_HR_HOLE_FIRST. */
#define MB_RMAP_HR_HOLE_FIRST 0x0008u
/** @brief MB_RMAP_HR_HOLE_LAST. */
#define MB_RMAP_HR_HOLE_LAST 0x000Bu
/** @brief MB_RMAP_HR_UNMAPPED_FIRST. */
#define MB_RMAP_HR_UNMAPPED_FIRST 0x0010u
/** @brief MB_RMAP_HR_UNMAPPED_LAST. */
#define MB_RMAP_HR_UNMAPPED_LAST 0x0017u

/* coils. */
/** @brief MB_RMAP_CO_LED. */
#define MB_RMAP_CO_LED 0x0000u
/** @brief MB_RMAP_CO_FIXTURE1. */
#define MB_RMAP_CO_FIXTURE1 0x0001u
/** @brief MB_RMAP_CO_FIXTURE2. */
#define MB_RMAP_CO_FIXTURE2 0x0002u
/** @brief MB_RMAP_CO_FIXTURE3. */
#define MB_RMAP_CO_FIXTURE3 0x0003u
/** @brief MB_RMAP_CO_FIXTURE4. */
#define MB_RMAP_CO_FIXTURE4 0x0004u
/** @brief MB_RMAP_CO_FIXTURE5. */
#define MB_RMAP_CO_FIXTURE5 0x0005u
/** @brief MB_RMAP_CO_FIXTURE6. */
#define MB_RMAP_CO_FIXTURE6 0x0006u
/** @brief MB_RMAP_CO_FIXTURE7. */
#define MB_RMAP_CO_FIXTURE7 0x0007u

/* discrete inputs. */
/** @brief MB_RMAP_DI_KEY1. */
#define MB_RMAP_DI_KEY1 0x0000u
/** @brief MB_RMAP_DI_KEY2. */
#define MB_RMAP_DI_KEY2 0x0001u
/** @brief MB_RMAP_DI_AT24_ONLINE. */
#define MB_RMAP_DI_AT24_ONLINE 0x0002u
/** @brief MB_RMAP_DI_RESERVED. */
#define MB_RMAP_DI_RESERVED 0x0003u

/* input registers. */
/** @brief MB_RMAP_IR_ENABLE_MIRROR. */
#define MB_RMAP_IR_ENABLE_MIRROR 0x0000u
/** @brief MB_RMAP_IR_TICK_LO. */
#define MB_RMAP_IR_TICK_LO 0x0001u
/** @brief MB_RMAP_IR_TICK_HI. */
#define MB_RMAP_IR_TICK_HI 0x0002u
/** @brief MB_RMAP_IR_REQUESTS_LO. */
#define MB_RMAP_IR_REQUESTS_LO 0x0003u
/** @brief MB_RMAP_IR_RESPONSES_LO. */
#define MB_RMAP_IR_RESPONSES_LO 0x0004u
/** @brief MB_RMAP_IR_ERRORS_LO. */
#define MB_RMAP_IR_ERRORS_LO 0x0005u
/** @brief MB_RMAP_IR_DISCRETE_MIRROR. */
#define MB_RMAP_IR_DISCRETE_MIRROR 0x0006u
/** @brief MB_RMAP_IR_COILS_MIRROR. */
#define MB_RMAP_IR_COILS_MIRROR 0x0007u

#ifdef MB_REGMAP_CHECK
#include "modbus.h"

/* The generated map must match the shipped protocol core exactly. */
_Static_assert(MB_RMAP_HR_ENABLE == MB_HR_ENABLE, "regmap mismatch: MB_HR_ENABLE");
_Static_assert(MB_RMAP_HR_PERIOD == MB_HR_PERIOD, "regmap mismatch: MB_HR_PERIOD");
_Static_assert(MB_RMAP_HR_THRESHOLD == MB_HR_THRESHOLD, "regmap mismatch: MB_HR_THRESHOLD");
_Static_assert(MB_RMAP_HR_HEARTBEAT == MB_HR_HEARTBEAT, "regmap mismatch: MB_HR_HEARTBEAT");
_Static_assert(MB_RMAP_HR_SCRATCH_HI == MB_HR_SCRATCH_HI, "regmap mismatch: MB_HR_SCRATCH_HI");
_Static_assert(MB_RMAP_HR_SCRATCH_LO == MB_HR_SCRATCH_LO, "regmap mismatch: MB_HR_SCRATCH_LO");
_Static_assert(MB_RMAP_HR_COUNTER_HI == MB_HR_COUNTER_HI, "regmap mismatch: MB_HR_COUNTER_HI");
_Static_assert(MB_RMAP_HR_COUNTER_LO == MB_HR_COUNTER_LO, "regmap mismatch: MB_HR_COUNTER_LO");
_Static_assert(MB_RMAP_HR_STATUS_FW == MB_HR_STATUS_FW, "regmap mismatch: MB_HR_STATUS_FW");
_Static_assert(MB_RMAP_HR_STATUS_LAST_EX == MB_HR_STATUS_LAST_EX,
               "regmap mismatch: MB_HR_STATUS_LAST_EX");
_Static_assert(MB_RMAP_HR_STATUS_WRITES == MB_HR_STATUS_WRITES,
               "regmap mismatch: MB_HR_STATUS_WRITES");
_Static_assert(MB_RMAP_HR_CMD == MB_HR_CMD, "regmap mismatch: MB_HR_CMD");
_Static_assert(MB_RMAP_HR_CFG_BAUD == MB_HR_CFG_BAUD, "regmap mismatch: MB_HR_CFG_BAUD");
_Static_assert(MB_RMAP_HR_CFG_UNIT == MB_HR_CFG_UNIT, "regmap mismatch: MB_HR_CFG_UNIT");
_Static_assert(MB_RMAP_HR_CFG_COMMIT == MB_HR_CFG_COMMIT, "regmap mismatch: MB_HR_CFG_COMMIT");
_Static_assert(MB_RMAP_HR_CFG_FACTORY == MB_HR_CFG_FACTORY, "regmap mismatch: MB_HR_CFG_FACTORY");
_Static_assert(MB_RMAP_HR_STATUS_CFG_STATE == MB_HR_STATUS_CFG_STATE,
               "regmap mismatch: MB_HR_STATUS_CFG_STATE");
_Static_assert(MB_RMAP_HR_STATUS_CFG_ROLLBACKS == MB_HR_STATUS_CFG_ROLLBACKS,
               "regmap mismatch: MB_HR_STATUS_CFG_ROLLBACKS");
_Static_assert(MB_RMAP_HR_STATUS_CFG_COMMITS == MB_HR_STATUS_CFG_COMMITS,
               "regmap mismatch: MB_HR_STATUS_CFG_COMMITS");
_Static_assert(MB_RMAP_HR_STATUS_RST_CAUSE == MB_HR_STATUS_RST_CAUSE,
               "regmap mismatch: MB_HR_STATUS_RST_CAUSE");
_Static_assert(MB_RMAP_HR_PARAM_FIRST == MB_HR_PARAM_FIRST, "regmap mismatch: MB_HR_PARAM_FIRST");
_Static_assert(MB_RMAP_HR_PARAM_LAST == MB_HR_PARAM_LAST, "regmap mismatch: MB_HR_PARAM_LAST");
_Static_assert(MB_RMAP_HR_READ_FIRST == MB_HR_READ_FIRST, "regmap mismatch: MB_HR_READ_FIRST");
_Static_assert(MB_RMAP_HR_READ_LAST == MB_HR_READ_LAST, "regmap mismatch: MB_HR_READ_LAST");
_Static_assert(MB_RMAP_HR_HOLE_FIRST == MB_HR_HOLE_FIRST, "regmap mismatch: MB_HR_HOLE_FIRST");
_Static_assert(MB_RMAP_HR_HOLE_LAST == MB_HR_HOLE_LAST, "regmap mismatch: MB_HR_HOLE_LAST");
_Static_assert(MB_RMAP_HR_UNMAPPED_FIRST == MB_HR_UNMAPPED_FIRST,
               "regmap mismatch: MB_HR_UNMAPPED_FIRST");
_Static_assert(MB_RMAP_HR_UNMAPPED_LAST == MB_HR_UNMAPPED_LAST,
               "regmap mismatch: MB_HR_UNMAPPED_LAST");
_Static_assert(MB_RMAP_FW_VERSION == MB_HR_FW_VERSION, "regmap mismatch: MB_HR_FW_VERSION");
_Static_assert(MB_RMAP_DEFAULT_UNIT == MB_HR_CFG_UNIT_DEFAULT,
               "regmap mismatch: MB_HR_CFG_UNIT_DEFAULT");
_Static_assert(MB_RMAP_DEFAULT_BAUD == MB_HR_CFG_BAUD_DEFAULT,
               "regmap mismatch: MB_HR_CFG_BAUD_DEFAULT");
_Static_assert(MB_RMAP_COIL_COUNT == MB_COIL_COUNT, "regmap mismatch: MB_COIL_COUNT");
_Static_assert(MB_RMAP_DI_COUNT == MB_DI_COUNT, "regmap mismatch: MB_DI_COUNT");
_Static_assert(MB_RMAP_INPUT_COUNT == MB_INPUT_COUNT, "regmap mismatch: MB_INPUT_COUNT");
_Static_assert(MB_RMAP_HOLDING_COUNT == MB_HOLDING_COUNT, "regmap mismatch: MB_HOLDING_COUNT");
#endif /* MB_REGMAP_CHECK */

#ifdef MB_REGMAP_EMIT_TABLE
typedef enum {
    MB_RMAP_KIND_COIL = 0,
    MB_RMAP_KIND_DI = 1,
    MB_RMAP_KIND_IR = 2,
    MB_RMAP_KIND_HR = 3
} MbRegmapKind;

typedef enum {
    MB_RMAP_ACCESS_RO = 0,
    MB_RMAP_ACCESS_RW = 1,
    MB_RMAP_ACCESS_WO = 2,
    MB_RMAP_ACCESS_NA = 3
} MbRegmapAccess;

typedef struct {
    uint16_t addr;
    uint8_t kind;
    uint8_t access;
    uint16_t min;
    uint16_t max;
    const char *name;
} MbRegmapEntry;

static const MbRegmapEntry g_mb_regmap[] = {
    {0x0000u, MB_RMAP_KIND_COIL, MB_RMAP_ACCESS_RW, 0u, 1u, "LED"},
    {0x0001u, MB_RMAP_KIND_COIL, MB_RMAP_ACCESS_RW, 0u, 1u, "FIXTURE1"},
    {0x0002u, MB_RMAP_KIND_COIL, MB_RMAP_ACCESS_RW, 0u, 1u, "FIXTURE2"},
    {0x0003u, MB_RMAP_KIND_COIL, MB_RMAP_ACCESS_RW, 0u, 1u, "FIXTURE3"},
    {0x0004u, MB_RMAP_KIND_COIL, MB_RMAP_ACCESS_RW, 0u, 1u, "FIXTURE4"},
    {0x0005u, MB_RMAP_KIND_COIL, MB_RMAP_ACCESS_RW, 0u, 1u, "FIXTURE5"},
    {0x0006u, MB_RMAP_KIND_COIL, MB_RMAP_ACCESS_RW, 0u, 1u, "FIXTURE6"},
    {0x0007u, MB_RMAP_KIND_COIL, MB_RMAP_ACCESS_RW, 0u, 1u, "FIXTURE7"},
    {0x0000u, MB_RMAP_KIND_DI, MB_RMAP_ACCESS_RO, 0u, 0u, "KEY1"},
    {0x0001u, MB_RMAP_KIND_DI, MB_RMAP_ACCESS_RO, 0u, 0u, "KEY2"},
    {0x0002u, MB_RMAP_KIND_DI, MB_RMAP_ACCESS_RO, 0u, 0u, "AT24_ONLINE"},
    {0x0003u, MB_RMAP_KIND_DI, MB_RMAP_ACCESS_RO, 0u, 0u, "RESERVED"},
    {0x0000u, MB_RMAP_KIND_IR, MB_RMAP_ACCESS_RO, 0u, 0u, "ENABLE_MIRROR"},
    {0x0001u, MB_RMAP_KIND_IR, MB_RMAP_ACCESS_RO, 0u, 0u, "TICK_LO"},
    {0x0002u, MB_RMAP_KIND_IR, MB_RMAP_ACCESS_RO, 0u, 0u, "TICK_HI"},
    {0x0003u, MB_RMAP_KIND_IR, MB_RMAP_ACCESS_RO, 0u, 0u, "REQUESTS_LO"},
    {0x0004u, MB_RMAP_KIND_IR, MB_RMAP_ACCESS_RO, 0u, 0u, "RESPONSES_LO"},
    {0x0005u, MB_RMAP_KIND_IR, MB_RMAP_ACCESS_RO, 0u, 0u, "ERRORS_LO"},
    {0x0006u, MB_RMAP_KIND_IR, MB_RMAP_ACCESS_RO, 0u, 0u, "DISCRETE_MIRROR"},
    {0x0007u, MB_RMAP_KIND_IR, MB_RMAP_ACCESS_RO, 0u, 0u, "COILS_MIRROR"},
    {0x0000u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RW, 0u, 2u, "ENABLE"},
    {0x0001u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RW, 1u, 1000u, "PERIOD"},
    {0x0002u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RW, 0u, 1000u, "THRESHOLD"},
    {0x0003u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RW, 1u, 1000u, "HEARTBEAT"},
    {0x0004u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RW, 0u, 65535u, "SCRATCH_HI"},
    {0x0005u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RW, 0u, 65535u, "SCRATCH_LO"},
    {0x0006u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RO, 0u, 0u, "COUNTER_HI"},
    {0x0007u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RO, 0u, 0u, "COUNTER_LO"},
    {0x0008u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_NA, 0u, 0u, "HOLE0"},
    {0x0009u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_NA, 0u, 0u, "HOLE1"},
    {0x000Au, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_NA, 0u, 0u, "HOLE2"},
    {0x000Bu, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_NA, 0u, 0u, "HOLE3"},
    {0x000Cu, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RO, 0u, 65535u, "STATUS_FW"},
    {0x000Du, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RO, 0u, 4u, "STATUS_LAST_EX"},
    {0x000Eu, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RO, 0u, 65535u, "STATUS_WRITES"},
    {0x000Fu, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_WO, 0u, 244u, "CMD"},
    {0x0010u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_NA, 0u, 0u, "UNMAPPED0"},
    {0x0011u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_NA, 0u, 0u, "UNMAPPED1"},
    {0x0012u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_NA, 0u, 0u, "UNMAPPED2"},
    {0x0013u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_NA, 0u, 0u, "UNMAPPED3"},
    {0x0014u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_NA, 0u, 0u, "UNMAPPED4"},
    {0x0015u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_NA, 0u, 0u, "UNMAPPED5"},
    {0x0016u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_NA, 0u, 0u, "UNMAPPED6"},
    {0x0017u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_NA, 0u, 0u, "UNMAPPED7"},
    {0x0018u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RW, 12u, 1152u, "CFG_BAUD"},
    {0x0019u, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RW, 1u, 247u, "CFG_UNIT"},
    {0x001Au, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_WO, 42435u, 42435u, "CFG_COMMIT"},
    {0x001Bu, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_WO, 23294u, 23294u, "CFG_FACTORY"},
    {0x001Cu, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RO, 0u, 2u, "STATUS_CFG_STATE"},
    {0x001Du, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RO, 0u, 65535u, "STATUS_CFG_ROLLBACKS"},
    {0x001Eu, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RO, 0u, 65535u, "STATUS_CFG_COMMITS"},
    {0x001Fu, MB_RMAP_KIND_HR, MB_RMAP_ACCESS_RO, 0u, 65535u, "STATUS_RST_CAUSE"},
};

#define MB_RMAP_ENTRY_COUNT (sizeof(g_mb_regmap) / sizeof(g_mb_regmap[0]))
#endif /* MB_REGMAP_EMIT_TABLE */

#endif /* MODBUS_REGMAP_GEN_H */
