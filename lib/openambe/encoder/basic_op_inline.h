/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * OpenRTX: inline versions of the most used ETSI basic operators, with the
 * results of the reference implementation in basicop2.cc. There each
 * operator is a function in another file, so every multiply-add of the
 * encoder cost a call and a write to the Overflow flag; nothing outside
 * basicop2.cc reads Overflow or Carry, so these do not set them. On the
 * Cortex-M4 they use the saturating DSP instructions.
 *
 * Included by basic_op.h, except in basicop2.cc.
 */

#ifndef BASIC_OP_INLINE_H
#define BASIC_OP_INLINE_H

#include <stdint.h>

#if defined(__ARM_FEATURE_DSP)
/*
 * The saturating instructions, as inline assembly: the ACLE intrinsics
 * (__qadd, __ssat...) are missing from older arm_acle.h, the Miosix one
 * included.
 */
static inline int32_t bo_qadd(int32_t a, int32_t b)
{
    int32_t r;
    __asm__("qadd %0, %1, %2" : "=r"(r) : "r"(a), "r"(b));
    return r;
}

static inline int32_t bo_qsub(int32_t a, int32_t b)
{
    int32_t r;
    __asm__("qsub %0, %1, %2" : "=r"(r) : "r"(a), "r"(b));
    return r;
}

static inline int32_t bo_ssat16(int32_t a)
{
    int32_t r;
    __asm__("ssat %0, #16, %1" : "=r"(r) : "r"(a));
    return r;
}
#endif

static inline Word16 saturate(Word32 L_var1)
{
#if defined(__ARM_FEATURE_DSP)
    return (Word16)bo_ssat16(L_var1);
#else
    if (L_var1 > 0x00007fffL)
        return MAX_16;
    if (L_var1 < (Word32)0xffff8000L)
        return MIN_16;
    return (Word16)L_var1;
#endif
}

static inline Word32 L_add(Word32 L_var1, Word32 L_var2)
{
#if defined(__ARM_FEATURE_DSP)
    return bo_qadd(L_var1, L_var2);
#else
    int64_t sum = (int64_t)L_var1 + L_var2;
    if (sum > MAX_32)
        return MAX_32;
    if (sum < (int64_t)MIN_32)
        return MIN_32;
    return (Word32)sum;
#endif
}

static inline Word32 L_sub(Word32 L_var1, Word32 L_var2)
{
#if defined(__ARM_FEATURE_DSP)
    return bo_qsub(L_var1, L_var2);
#else
    int64_t diff = (int64_t)L_var1 - L_var2;
    if (diff > MAX_32)
        return MAX_32;
    if (diff < (int64_t)MIN_32)
        return MIN_32;
    return (Word32)diff;
#endif
}

/* 2 * var1 * var2, saturated: only -32768 * -32768 overflows */
static inline Word32 L_mult(Word16 var1, Word16 var2)
{
    Word32 product = (Word32)var1 * (Word32)var2;
#if defined(__ARM_FEATURE_DSP)
    return bo_qadd(product, product);
#else
    return (product != (Word32)0x40000000L) ? (product * 2) : MAX_32;
#endif
}

static inline Word32 L_mac(Word32 L_var3, Word16 var1, Word16 var2)
{
    return L_add(L_var3, L_mult(var1, var2));
}

static inline Word32 L_msu(Word32 L_var3, Word16 var1, Word16 var2)
{
    return L_sub(L_var3, L_mult(var1, var2));
}

static inline Word16 add(Word16 var1, Word16 var2)
{
    return saturate((Word32)var1 + var2);
}

static inline Word16 sub(Word16 var1, Word16 var2)
{
    return saturate((Word32)var1 - var2);
}

static inline Word16 abs_s(Word16 var1)
{
    if (var1 == MIN_16)
        return MAX_16;
    return (var1 < 0) ? (Word16)-var1 : var1;
}

static inline Word16 negate(Word16 var1)
{
    return (var1 == MIN_16) ? MAX_16 : (Word16)-var1;
}

static inline Word32 L_negate(Word32 L_var1)
{
    return (L_var1 == MIN_32) ? MAX_32 : -L_var1;
}

static inline Word16 extract_h(Word32 L_var1)
{
    return (Word16)(L_var1 >> 16);
}

static inline Word16 extract_l(Word32 L_var1)
{
    return (Word16)L_var1;
}

static inline Word32 L_deposit_h(Word16 var1)
{
    return (Word32)((uint32_t)(int32_t)var1 << 16);
}

static inline Word32 L_deposit_l(Word16 var1)
{
    return (Word32)var1;
}

/* (var1 * var2) >> 15, saturated */
static inline Word16 mult(Word16 var1, Word16 var2)
{
    return saturate(((Word32)var1 * (Word32)var2) >> 15);
}

static inline Word16 mult_r(Word16 var1, Word16 var2)
{
    return saturate((((Word32)var1 * (Word32)var2) + 0x00004000L) >> 15);
}

static inline Word16 round(Word32 L_var1)
{
    return extract_h(L_add(L_var1, (Word32)0x00008000L));
}

static inline Word16 shl(Word16 var1, Word16 var2);

static inline Word16 shr(Word16 var1, Word16 var2)
{
    if (var2 < 0)
        return shl(var1, (var2 < -16) ? 16 : (Word16)-var2);
    if (var2 >= 15)
        return (var1 < 0) ? -1 : 0;
    return (Word16)(var1 >> var2);
}

static inline Word16 shl(Word16 var1, Word16 var2)
{
    if (var2 < 0)
        return shr(var1, (var2 < -16) ? 16 : (Word16)-var2);
    if (var2 > 15)
        return (var1 == 0) ? 0 : ((var1 > 0) ? MAX_16 : MIN_16);

    Word32 result = (Word32)var1 * ((Word32)1 << var2);
    if (result != (Word32)(Word16)result)
        return (var1 > 0) ? MAX_16 : MIN_16;
    return (Word16)result;
}

static inline Word32 L_shl(Word32 L_var1, Word16 var2);

static inline Word32 L_shr(Word32 L_var1, Word16 var2)
{
    if (var2 < 0)
        return L_shl(L_var1, (var2 < -32) ? 32 : (Word16)-var2);
    if (var2 >= 31)
        return (L_var1 < 0) ? -1 : 0;
    return L_var1 >> var2;
}

/* Saturates as the reference, which doubles one bit at a time */
static inline Word32 L_shl(Word32 L_var1, Word16 var2)
{
    if (var2 <= 0)
        return L_shr(L_var1, (var2 < -32) ? 32 : (Word16)-var2);
    if (var2 >= 31)
        return (L_var1 == 0) ? 0 : ((L_var1 > 0) ? MAX_32 : MIN_32);
    if (L_var1 > (MAX_32 >> var2))
        return MAX_32;
    if (L_var1 < (MIN_32 >> var2))
        return MIN_32;
    return (Word32)((uint32_t)L_var1 << var2);
}

static inline Word16 shr_r(Word16 var1, Word16 var2)
{
    if (var2 > 15)
        return 0;

    Word16 var_out = shr(var1, var2);
    if ((var2 > 0) && ((var1 & ((Word16)1 << (var2 - 1))) != 0))
        var_out++;
    return var_out;
}

static inline Word32 L_shr_r(Word32 L_var1, Word16 var2)
{
    if (var2 > 31)
        return 0;

    Word32 L_var_out = L_shr(L_var1, var2);
    if ((var2 > 0) && ((L_var1 & ((Word32)1 << (var2 - 1))) != 0))
        L_var_out++;
    return L_var_out;
}

/* Left shifts to normalise var1: 0 for 0, 15 for -1 */
static inline Word16 norm_s(Word16 var1)
{
    if (var1 == 0)
        return 0;
    if (var1 == (Word16)0xffff)
        return 15;

    uint32_t v = (uint32_t)(uint16_t)((var1 < 0) ? (Word16)~var1 : var1);
    return (Word16)(__builtin_clz(v) - 17);
}

/* Left shifts to normalise L_var1: 0 for 0, 31 for -1 */
static inline Word16 norm_l(Word32 L_var1)
{
    if (L_var1 == 0)
        return 0;
    if (L_var1 == (Word32)0xffffffffL)
        return 31;

    uint32_t v = (uint32_t)((L_var1 < 0) ? ~L_var1 : L_var1);
    return (Word16)(__builtin_clz(v) - 1);
}

#endif // BASIC_OP_INLINE_H
