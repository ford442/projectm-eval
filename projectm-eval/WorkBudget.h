/**
 * @file WorkBudget.h
 * @brief A cap on the work one program execution may do.
 *
 * loop() and while() run up to MAX_LOOP_COUNT (1048576) iterations, and memset()/memcpy() touch
 * up to every entry of megabuf (8388608). Each is bounded on its own, but a loop around a memset
 * multiplies them (loop(1048576, memset(0, 1, 8388608)) writes 8.8e12 values), and because the
 * program comes from a preset file, a preset could stall the render thread for hours. The
 * fuzzer found exactly that (fuzz_eval_compile timeouts).
 *
 * So every execution has a budget of work units: one per loop()/while() iteration and one per
 * megabuf entry a memset()/memcpy() writes. The budget is PRJM_EVAL_WORK_BUDGET, four full
 * megabuf clears; it is reset when a program is compiled and when projectm_eval_code_execute()
 * starts. When it runs out, loops stop iterating and memset()/memcpy() copy what is left of the
 * budget, then nothing. The counting is exact and does not depend on timing, so a native build
 * and the WebAssembly build stop at the same point and produce the same result.
 *
 * The counter is per thread (a program executes on one thread at a time; per-pixel code runs on
 * one context per thread), so there is no sharing and no locking.
 */
#pragma once

#include <stdint.h>

#if defined(_MSC_VER) && !defined(__clang__)
#define PRJM_EVAL_THREAD_LOCAL __declspec(thread)
#else
#define PRJM_EVAL_THREAD_LOCAL _Thread_local
#endif

/** Work units one execution may spend: 4 * 8388608, i.e. four full megabuf clears. */
#define PRJM_EVAL_WORK_BUDGET ((int64_t) 1 << 25)

extern PRJM_EVAL_THREAD_LOCAL int64_t prjm_eval_work_remaining;

/** Gives the calling thread a full budget. */
static inline void prjm_eval_work_reset(void)
{
    prjm_eval_work_remaining = PRJM_EVAL_WORK_BUDGET;
}

/**
 * @brief Spends up to @a units from the budget.
 * @return The units actually granted: @a units, or what was left, or 0 when the budget is spent.
 */
static inline int64_t prjm_eval_work_take(int64_t units)
{
    int64_t granted = units;
    if (granted > prjm_eval_work_remaining)
    {
        granted = prjm_eval_work_remaining;
    }
    if (granted < 0)
    {
        granted = 0;
    }
    prjm_eval_work_remaining -= granted;
    return granted;
}
