/**
 * @file modbus_codec.h
 * @brief Industrial 32-bit byte-order codecs (ABCD/CDAB/BADC/DCBA).
 *
 * Pure C11, no STM32 header and no dependency on the RTU frame engine, so the
 * exact same code is compiled into the host tests and the firmware.
 *
 * Naming convention: a 32-bit value is written most-significant byte first as
 * A B C D. On the Modbus wire it occupies two 16-bit registers, each of which
 * is transmitted big-endian:
 *
 *   ABCD -> reg0 = A<<8|B, reg1 = C<<8|D   (big-endian, default)
 *   CDAB -> reg0 = C<<8|D, reg1 = A<<8|B   (word-swapped)
 *   BADC -> reg0 = B<<8|A, reg1 = D<<8|C   (byte-swapped in each word)
 *   DCBA -> reg0 = D<<8|C, reg1 = B<<8|A   (fully little-endian)
 */
#ifndef MODBUS_CODEC_H
#define MODBUS_CODEC_H

#include <stdint.h>

/** @brief type. */
typedef enum {
    MB_BYTE_ORDER_ABCD = 0,
    MB_BYTE_ORDER_CDAB,
    MB_BYTE_ORDER_BADC,
    MB_BYTE_ORDER_DCBA,
    MB_BYTE_ORDER_COUNT
} MbByteOrder;

/* 4-byte array codecs. out/in are always A,B,C,D order after decoding. */
/** @brief Operation.
 * @param[in] order 参数。
 * @param[in] value 参数。
 * @param[in] out 参数。
 * @return 执行结果。
 */
uint32_t Mb_CodecPutU32(MbByteOrder order, uint32_t value, uint8_t out[4]);
/** @brief Operation.
 * @param[in] order 参数。
 * @param[in] in 参数。
 * @return 执行结果。
 */
uint32_t Mb_CodecGetU32(MbByteOrder order, const uint8_t in[4]);

/** @brief Operation.
 * @param[in] order 参数。
 * @param[in] value 参数。
 * @param[in] out 参数。
 * @return 执行结果。
 */
int32_t Mb_CodecPutI32(MbByteOrder order, int32_t value, uint8_t out[4]);
/** @brief Operation.
 * @param[in] order 参数。
 * @param[in] in 参数。
 * @return 执行结果。
 */
int32_t Mb_CodecGetI32(MbByteOrder order, const uint8_t in[4]);

/** @brief Operation.
 * @param[in] order 参数。
 * @param[in] value 参数。
 * @param[in] out 参数。
 * @return 执行结果。
 */
float Mb_CodecPutF32(MbByteOrder order, float value, uint8_t out[4]);
/** @brief Operation.
 * @param[in] order 参数。
 * @param[in] in 参数。
 * @return 执行结果。
 */
float Mb_CodecGetF32(MbByteOrder order, const uint8_t in[4]);

/* Register-pair codecs, the form used by FC03/FC10 (two 16-bit registers). */
/** @brief Operation.
 * @param[in] order 参数。
 * @param[in] value 参数。
 * @param[in] regs 参数。
 */
void Mb_CodecPutU32Regs(MbByteOrder order, uint32_t value, uint16_t regs[2]);
/** @brief Operation.
 * @param[in] order 参数。
 * @param[in] reg0 参数。
 * @param[in] reg1 参数。
 * @return 执行结果。
 */
uint32_t Mb_CodecGetU32Regs(MbByteOrder order, uint16_t reg0, uint16_t reg1);

/** @brief Operation.
 * @param[in] order 参数。
 * @param[in] value 参数。
 * @param[in] regs 参数。
 * @return 执行结果。
 */
int32_t Mb_CodecPutI32Regs(MbByteOrder order, int32_t value, uint16_t regs[2]);
/** @brief Operation.
 * @param[in] order 参数。
 * @param[in] reg0 参数。
 * @param[in] reg1 参数。
 * @return 执行结果。
 */
int32_t Mb_CodecGetI32Regs(MbByteOrder order, uint16_t reg0, uint16_t reg1);

/** @brief Operation.
 * @param[in] order 参数。
 * @param[in] value 参数。
 * @param[in] regs 参数。
 * @return 执行结果。
 */
float Mb_CodecPutF32Regs(MbByteOrder order, float value, uint16_t regs[2]);
/** @brief Operation.
 * @param[in] order 参数。
 * @param[in] reg0 参数。
 * @param[in] reg1 参数。
 * @return 执行结果。
 */
float Mb_CodecGetF32Regs(MbByteOrder order, uint16_t reg0, uint16_t reg1);

#endif /* MODBUS_CODEC_H */
