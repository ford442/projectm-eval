/**
 * @file Saturate.h
 * @brief Saturating conversions from the evaluator's floating-point type to integers.
 *
 * Every place the evaluator turns a value into an integer (the %, | and & operators, loop()
 * counts, megabuf()/gmegabuf() indices, memcpy()/memset()/freembuf() arguments) goes through
 * these functions instead of a plain C cast. A C cast of a value outside the destination
 * type's range, or of NaN, is undefined behavior: x86 produces the "integer indefinite" value
 * (INT_MIN), WebAssembly's saturating truncation clamps, so a native build and the browser
 * could compute different results for the same preset.
 *
 * The defined result is the WebAssembly one:
 * - the value is truncated toward zero,
 * - a value above the type's maximum becomes the maximum, one below the minimum the minimum,
 * - NaN becomes 0.
 */
#pragma once

#include "CompilerTypes.h"

#include <stdint.h>
#include <string.h>

#if PRJM_F_SIZE == 4
typedef int32_t PRJM_EVAL_I;
#define PRJM_EVAL_I_MIN INT32_MIN
#define PRJM_EVAL_I_MAX INT32_MAX
#else
typedef int64_t PRJM_EVAL_I;
#define PRJM_EVAL_I_MIN INT64_MIN
#define PRJM_EVAL_I_MAX INT64_MAX
#endif

/**
 * @brief NaN test on the bit pattern.
 * Release builds use -ffast-math (cmake/FastMathOptimizations.cmake), under which isnan() and
 * value != value may be folded to false.
 */
static inline int prjm_eval_is_nan(PRJM_EVAL_F value)
{
#if PRJM_F_SIZE == 4
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return (bits & 0x7FFFFFFFu) > 0x7F800000u;
#else
    uint64_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return (bits & 0x7FFFFFFFFFFFFFFFull) > 0x7FF0000000000000ull;
#endif
}

/**
 * @brief Converts a value to the evaluator's integer type (int64_t, int32_t with PRJM_F_SIZE 4), saturating.
 */
static inline PRJM_EVAL_I prjm_eval_saturate_int(PRJM_EVAL_F value)
{
    /* -(type)MIN is 2^(bits-1), a power of two and therefore exact in either float type,
     * unlike (type)MAX, which rounds up to that same value. */
    const PRJM_EVAL_F limit = -(PRJM_EVAL_F) PRJM_EVAL_I_MIN;
    if (prjm_eval_is_nan(value))
    {
        return 0;
    }
    if (value >= limit)
    {
        return PRJM_EVAL_I_MAX;
    }
    if (value <= -limit)
    {
        return PRJM_EVAL_I_MIN;
    }
    return (PRJM_EVAL_I) value;
}

/**
 * @brief Converts a value to int32_t, saturating. Used for memory indices and counts.
 */
static inline int32_t prjm_eval_saturate_int32(PRJM_EVAL_F value)
{
    const PRJM_EVAL_F limit = 2147483648.0; /* 2^31, exact in float and double */
    if (prjm_eval_is_nan(value))
    {
        return 0;
    }
    if (value >= limit)
    {
        return INT32_MAX;
    }
    if (value <= -limit)
    {
        return INT32_MIN;
    }
    return (int32_t) value;
}
