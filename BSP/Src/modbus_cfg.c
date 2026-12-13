#include "modbus_cfg.h"
#include "modbus.h"
#include "bsp_includes.h"

_Static_assert(sizeof(MbCfgImage) == 16u, "config image must stay 16 B");
_Static_assert(offsetof(MbCfgImage, crc) == 12u, "CRC must cover the first 12 B");

#define CFG_FLASH_KEY1  0x45670123u
#define CFG_FLASH_KEY2  0xCDEF89ABu

void MbCfg_ImagePack(MbCfgImage *img, uint8_t unit, uint32_t baud)
{
    if (img == NULL)
        return;
    img->magic = MB_CFG_MAGIC;
    img->version = MB_CFG_VERSION;
    img->unit = unit;
    img->reserved = 0u;
    img->baud = baud;
    img->crc = Mb_Crc16((const uint8_t *)img, 12u);
    img->pad = 0u;
}

int MbCfg_ImageValid(const MbCfgImage *img)
{
    if (img == NULL || img->magic != MB_CFG_MAGIC ||
        img->version != MB_CFG_VERSION || img->unit < 1u || img->unit > 247u ||
        !Mb_BaudValid(img->baud))
        return 0;
    return Mb_Crc16((const uint8_t *)img, 12u) == img->crc;
}

static int flash_wait(void)
{
    uint32_t guard = 2000000u;
    while ((FLASH->SR & FLASH_SR_BSY) != 0u) {
        if (--guard == 0u)
            return 0;
    }
    return (FLASH->SR & (FLASH_SR_PGERR | FLASH_SR_WRPRTERR)) == 0u;
}

static void flash_unlock(void)
{
    if ((FLASH->CR & FLASH_CR_LOCK) != 0u) {
        FLASH->KEYR = CFG_FLASH_KEY1;
        FLASH->KEYR = CFG_FLASH_KEY2;
    }
}

static void flash_lock(void)
{
    FLASH->CR |= FLASH_CR_LOCK;
}

static int flash_erase_page(void)
{
    flash_unlock();
    FLASH->SR = FLASH_SR_PGERR | FLASH_SR_WRPRTERR;
    FLASH->CR |= FLASH_CR_PER;
    FLASH->AR = MB_CFG_FLASH_ADDR;
    FLASH->CR |= FLASH_CR_STRT;
    int ok = flash_wait();
    FLASH->CR &= ~FLASH_CR_PER;
    flash_lock();
    return ok;
}

static int flash_program(const uint8_t *data, uint32_t len)
{
    flash_unlock();
    FLASH->SR = FLASH_SR_PGERR | FLASH_SR_WRPRTERR;
    FLASH->CR |= FLASH_CR_PG;
    int ok = 1;
    for (uint32_t i = 0u; i < len; i += 2u) {
        uint16_t half = (uint16_t)(data[i] | ((uint16_t)data[i + 1u] << 8));
        *(volatile uint16_t *)(MB_CFG_FLASH_ADDR + i) = half;
        if (!flash_wait()) {
            ok = 0;
            break;
        }
    }
    FLASH->CR &= ~FLASH_CR_PG;
    flash_lock();
    return ok;
}

int MbCfg_Load(MbCfgImage *img)
{
    if (img == NULL)
        return 0;
    const volatile MbCfgImage *src = (const volatile MbCfgImage *)MB_CFG_FLASH_ADDR;
    MbCfgImage copy;
    copy.magic = src->magic;
    copy.version = src->version;
    copy.unit = src->unit;
    copy.reserved = src->reserved;
    copy.baud = src->baud;
    copy.crc = src->crc;
    copy.pad = src->pad;
    if (!MbCfg_ImageValid(&copy))
        return 0;
    *img = copy;
    return 1;
}

int MbCfg_Erase(void)
{
    return flash_erase_page();
}

int MbCfg_Save(uint8_t unit, uint32_t baud)
{
    MbCfgImage img;
    MbCfg_ImagePack(&img, unit, baud);
    if (!MbCfg_ImageValid(&img))
        return 0;
    if (!flash_erase_page())
        return 0;
    if (!flash_program((const uint8_t *)&img, (uint32_t)sizeof(img)))
        return 0;
    const volatile MbCfgImage *check =
        (const volatile MbCfgImage *)MB_CFG_FLASH_ADDR;
    return check->magic == img.magic && check->crc == img.crc;
}

int MbCfg_FactoryKeyHeld(uint32_t hold_ms)
{
    if (Read_Pin_Level(KEY_ID_1) != 0)
        return 0;
    uint32_t waited = 0u;
    while (waited < hold_ms) {
        Delay_ms(10u);
        waited += 10u;
        if (Read_Pin_Level(KEY_ID_1) != 0)
            return 0;
    }
    return 1;
}
