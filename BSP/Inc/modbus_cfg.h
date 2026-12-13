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

#define MB_CFG_FLASH_ADDR   0x0800FC00u  /* last 1 KiB page of 64 KiB */
#define MB_CFG_MAGIC        0x4D424336u  /* "MBC6" */
#define MB_CFG_VERSION      6u

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint8_t unit;
    uint8_t reserved;
    uint32_t baud;
    uint16_t crc;
    uint16_t pad;
} MbCfgImage;

/* Pure image helpers (usable off-target). */
void MbCfg_ImagePack(MbCfgImage *img, uint8_t unit, uint32_t baud);
int MbCfg_ImageValid(const MbCfgImage *img);

/* Target-side flash operations. Return 1 on success, 0 on failure. */
int MbCfg_Load(MbCfgImage *img);
int MbCfg_Save(uint8_t unit, uint32_t baud);
int MbCfg_Erase(void);

/* Non-blocking boot key check helper: returns 1 when KEY1 is held long enough
 * to request a factory reset. Delay_ms is only used before IWDG starts. */
int MbCfg_FactoryKeyHeld(uint32_t hold_ms);

#endif /* MODBUS_CFG_H */
