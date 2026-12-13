#include "modbus_codec.h"

#include <string.h>

/* Byte permutation applied to the canonical A,B,C,D array during encoding. */
static const uint8_t k_perm[MB_BYTE_ORDER_COUNT][4] = {
    {0u, 1u, 2u, 3u},   /* ABCD */
    {2u, 3u, 0u, 1u},   /* CDAB */
    {1u, 0u, 3u, 2u},   /* BADC */
    {3u, 2u, 1u, 0u}    /* DCBA */
};

static uint32_t bits_from_float(float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static float float_from_bits(uint32_t bits)
{
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

uint32_t Mb_CodecPutU32(MbByteOrder order, uint32_t value, uint8_t out[4])
{
    if ((unsigned)order >= (unsigned)MB_BYTE_ORDER_COUNT || out == NULL)
        return value;
    const uint8_t abcd[4] = {
        (uint8_t)(value >> 24), (uint8_t)(value >> 16),
        (uint8_t)(value >> 8),  (uint8_t)value
    };
    for (unsigned i = 0u; i < 4u; ++i)
        out[i] = abcd[k_perm[order][i]];
    return value;
}

uint32_t Mb_CodecGetU32(MbByteOrder order, const uint8_t in[4])
{
    if ((unsigned)order >= (unsigned)MB_BYTE_ORDER_COUNT || in == NULL)
        return 0u;
    uint8_t abcd[4];
    for (unsigned i = 0u; i < 4u; ++i)
        abcd[k_perm[order][i]] = in[i];
    return ((uint32_t)abcd[0] << 24) | ((uint32_t)abcd[1] << 16) |
           ((uint32_t)abcd[2] << 8) | (uint32_t)abcd[3];
}

int32_t Mb_CodecPutI32(MbByteOrder order, int32_t value, uint8_t out[4])
{
    uint32_t bits = (uint32_t)value;
    Mb_CodecPutU32(order, bits, out);
    return value;
}

int32_t Mb_CodecGetI32(MbByteOrder order, const uint8_t in[4])
{
    return (int32_t)Mb_CodecGetU32(order, in);
}

float Mb_CodecPutF32(MbByteOrder order, float value, uint8_t out[4])
{
    Mb_CodecPutU32(order, bits_from_float(value), out);
    return value;
}

float Mb_CodecGetF32(MbByteOrder order, const uint8_t in[4])
{
    return float_from_bits(Mb_CodecGetU32(order, in));
}

void Mb_CodecPutU32Regs(MbByteOrder order, uint32_t value, uint16_t regs[2])
{
    if (regs == NULL)
        return;
    uint8_t bytes[4];
    Mb_CodecPutU32(order, value, bytes);
    regs[0] = (uint16_t)(((uint16_t)bytes[0] << 8) | bytes[1]);
    regs[1] = (uint16_t)(((uint16_t)bytes[2] << 8) | bytes[3]);
}

uint32_t Mb_CodecGetU32Regs(MbByteOrder order, uint16_t reg0, uint16_t reg1)
{
    uint8_t bytes[4];
    bytes[0] = (uint8_t)(reg0 >> 8);
    bytes[1] = (uint8_t)reg0;
    bytes[2] = (uint8_t)(reg1 >> 8);
    bytes[3] = (uint8_t)reg1;
    return Mb_CodecGetU32(order, bytes);
}

int32_t Mb_CodecPutI32Regs(MbByteOrder order, int32_t value, uint16_t regs[2])
{
    Mb_CodecPutU32Regs(order, (uint32_t)value, regs);
    return value;
}

int32_t Mb_CodecGetI32Regs(MbByteOrder order, uint16_t reg0, uint16_t reg1)
{
    return (int32_t)Mb_CodecGetU32Regs(order, reg0, reg1);
}

float Mb_CodecPutF32Regs(MbByteOrder order, float value, uint16_t regs[2])
{
    Mb_CodecPutU32Regs(order, bits_from_float(value), regs);
    return value;
}

float Mb_CodecGetF32Regs(MbByteOrder order, uint16_t reg0, uint16_t reg1)
{
    return float_from_bits(Mb_CodecGetU32Regs(order, reg0, reg1));
}
