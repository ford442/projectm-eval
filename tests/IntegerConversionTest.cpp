/**
 * @file IntegerConversionTest.cpp
 * @brief The saturating float-to-integer conversions (Saturate.h) and the compile-error paths
 *        that used to leak (run under LeakSanitizer to see the latter).
 */
#include <gtest/gtest.h>

#include <projectm-eval/api/projectm-eval.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

class IntegerConversionTest : public testing::Test
{
protected:
    void SetUp() override
    {
        m_globalMemory = projectm_eval_memory_buffer_create();
        m_context = projectm_eval_context_create(m_globalMemory, &m_globalRegisters);
    }

    void TearDown() override
    {
        projectm_eval_context_destroy(m_context);
        projectm_eval_memory_buffer_destroy(m_globalMemory);
    }

    /** @brief Compiles and runs @p code, returning the value of variable "r". */
    PRJM_EVAL_F Run(const char* code)
    {
        PRJM_EVAL_F* result = projectm_eval_context_register_variable(m_context, "r");
        *result = 0;
        auto* handle = projectm_eval_code_compile(m_context, code);
        EXPECT_NE(handle, nullptr) << code << ": " << projectm_eval_get_error(m_context, nullptr, nullptr);
        if (!handle)
        {
            return std::numeric_limits<PRJM_EVAL_F>::quiet_NaN();
        }
        projectm_eval_code_execute(handle);
        projectm_eval_code_destroy(handle);
        return *result;
    }

    struct projectm_eval_context* m_context{};
    projectm_eval_mem_buffer m_globalMemory{};
    PRJM_EVAL_F m_globalRegisters[100]{};
};

#if PRJM_F_SIZE == 4
constexpr PRJM_EVAL_F kIntMax = static_cast<PRJM_EVAL_F>(INT32_MAX);
constexpr PRJM_EVAL_F kIntMin = static_cast<PRJM_EVAL_F>(INT32_MIN);
#else
constexpr PRJM_EVAL_F kIntMax = static_cast<PRJM_EVAL_F>(INT64_MAX);
constexpr PRJM_EVAL_F kIntMin = static_cast<PRJM_EVAL_F>(INT64_MIN);
#endif

TEST_F(IntegerConversionTest, ModuloSaturatesItsOperands)
{
    // A divisor beyond the integer range becomes the maximum, so a small dividend is returned (truncated).
    EXPECT_EQ(Run("r = 5.5 % 1e308;"), 5.0);
    EXPECT_EQ(Run("r = -5.5 % 1e308;"), -5.0);
    EXPECT_EQ(Run("r = 5 % -1e308;"), 5.0);
    EXPECT_EQ(Run("x = 5.5; x %= 1e308; r = x;"), 5.0);
    // The dividend saturates to the maximum / minimum.
    EXPECT_EQ(Run("r = 1e308 % 1e308;"), 0.0);
    EXPECT_EQ(Run("r = -1e308 % 1e308;"), static_cast<PRJM_EVAL_F>(-1)); // MIN % MAX
    // MIN % -1 overflows in C; x % -1 is 0 for every x.
    EXPECT_EQ(Run("r = -1e308 % -1;"), 0.0);
    EXPECT_EQ(Run("x = -1e308; x %= -1; r = x;"), 0.0);
    EXPECT_EQ(Run("r = 7 % -1;"), 0.0);
    // NaN converts to 0: a NaN divisor yields 0 like a zero divisor, a NaN dividend 0.
    EXPECT_EQ(Run("n = 1e308 * 1e308; n = n - n; r = 7 % n;"), 0.0);
    EXPECT_EQ(Run("n = 1e308 * 1e308; n = n - n; r = n % 7;"), 0.0);
    EXPECT_EQ(Run("n = 1e308 * 1e308; n = n - n; r = (n | 3) + (n & 3);"), 3.0);
}

TEST_F(IntegerConversionTest, BitwiseOperatorsSaturateTheirOperands)
{
    EXPECT_EQ(Run("r = 1e308 | 0;"), kIntMax);
    EXPECT_EQ(Run("r = -1e308 | 0;"), kIntMin);
    EXPECT_EQ(Run("r = 1e308 & 6;"), 6.0);
    EXPECT_EQ(Run("r = -1e308 & 1e308;"), 0.0);
    EXPECT_EQ(Run("x = 1e308; x |= 0; r = x;"), kIntMax);
    EXPECT_EQ(Run("x = -1e308; x &= -1; r = x;"), kIntMin);
}

TEST_F(IntegerConversionTest, LoopCountSaturates)
{
    // A huge negative count runs nothing; a huge positive one runs the evaluator's cap.
    EXPECT_EQ(Run("r = 0; loop(-1e308, r += 1);"), 0.0);
    EXPECT_EQ(Run("r = 0; loop(1e308, r += 1);"), 1048576.0);
}

TEST_F(IntegerConversionTest, MemoryIndicesSaturate)
{
    // Out-of-range indices address nothing: reads give 0, writes are dropped.
    EXPECT_EQ(Run("megabuf(1e308) = 5; r = megabuf(1e308);"), 0.0);
    EXPECT_EQ(Run("megabuf(-1e308) = 5; r = megabuf(-1e308);"), 0.0);
    EXPECT_EQ(Run("gmegabuf(1e308) = 5; r = gmegabuf(1e308);"), 0.0);
    // These return their first argument (an infinity with 4-byte floats).
    EXPECT_EQ(Run("r = memset(-1e308, 3, 1e308);"), static_cast<PRJM_EVAL_F>(-1e308));
    EXPECT_EQ(Run("megabuf(0) = 4; r = memcpy(-1e308, 0, 1e308);"), static_cast<PRJM_EVAL_F>(-1e308));
    EXPECT_EQ(Run("r = memcpy(1, -1e308, 1e308) + megabuf(1);"), 1.0);
    EXPECT_EQ(Run("r = freembuf(1e308);"), static_cast<PRJM_EVAL_F>(1e308));
}

TEST_F(IntegerConversionTest, CompileErrorsInFunctionCallsDoNotLeak)
{
    // Leak-checked when run under LeakSanitizer: the argument list and the name used to leak.
    EXPECT_EQ(projectm_eval_code_compile(m_context, "loop(x);"), nullptr);
    EXPECT_EQ(projectm_eval_code_compile(m_context, "x = sin(1, 2, y + 3);"), nullptr);
    EXPECT_EQ(projectm_eval_code_compile(m_context, "x = nosuchfunction(1, y);"), nullptr);
    EXPECT_EQ(projectm_eval_code_compile(m_context, "x = 1 + if(1, sin(1, 2), 3);"), nullptr);
}
