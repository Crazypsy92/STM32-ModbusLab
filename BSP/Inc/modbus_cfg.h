/**
 * @file modbus_cfg.h
 * @brief Safe-config image stored in the last 1 KiB flash page.
 *
 * The record is written only from main-loop context (after a confirmed trial
 * window), never from an interrupt, and survives reset/power cycle. The boot
 * path validates magic + CRC before using it; a blank or corrupt page falls
 * back to the compiled defaults.
 */
#ifndef MODBUS_CFG_H
#define MODBUS_CFG_H

#include <stdint.h>

/** @brief MB_CFG_FLASH_ADDR. */
#define MB_CFG_FLASH_ADDR 0x0800FC00u /* last 1 KiB page of 64 KiB */
/** @brief MB_CFG_MAGIC. */
#define MB_CFG_MAGIC 0x4D424336u /* "MBC6" */
/** @brief MB_CFG_VERSION. */
#define MB_CFG_VERSION 6u

/** @brief MbCfgImage. */
typedef struct {
    /** @brief Operation.
     */
    uint32_t magic;
    /** @brief Operation.
     */
    uint16_t version;
    /** @brief Operation.
     */
    uint8_t unit;
    /** @brief Operation.
     */
    uint8_t reserved;
    /** @brief Operation.
     */
    uint32_t baud;
    /** @brief Operation.
     */
    uint16_t crc;
    /** @brief Operation.
     */
    uint16_t pad;
} MbCfgImage;

/* Pure image helpers (usable off-target). */
/** @brief Operation.
 * @param[in] img 参数。
 * @param[in] unit 参数。
 * @param[in] baud 参数。
 */
void MbCfg_ImagePack(MbCfgImage *img, uint8_t unit, uint32_t baud);
/** @brief img.
 * @param[in] img 参数。
 * @return 执行结果。
 */
int MbCfg_ImageValid(const MbCfgImage *img);

/* Target-side flash operations. Return 1 on success, 0 on failure. */
/** @brief img.
 * @param[in] img 参数。
 * @return 执行结果。
 */
int MbCfg_Load(MbCfgImage *img);
/** @brief Operation.
 * @param[in] unit 参数。
 * @param[in] baud 参数。
 * @return 执行结果。
 */
int MbCfg_Save(uint8_t unit, uint32_t baud);
/** @brief 擦除配置扇区（恢复出厂默认前的准备步骤）。 */
int MbCfg_Erase(void);

/* Non-blocking boot key check helper: returns 1 when KEY1 is held long enough
 * to request a factory reset. Delay_ms is only used before IWDG starts. */
/** @brief hold_ms.
 * @param[in] hold_ms 参数。
 * @return 执行结果。
 */
int MbCfg_FactoryKeyHeld(uint32_t hold_ms);

#endif /* MODBUS_CFG_H */
