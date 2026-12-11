/**
 * @file WorkBudgetTest.cpp
 * @brief The per-execution work budget (WorkBudget.h): loop(), while(), memset() and memcpy()
 *        stop doing work once an execution has spent four full megabuf clears.
 */
#include <gtest/gtest.h>

#include <projectm-eval/api/projectm-eval.h>

#include <chrono>

class WorkBudgetTest : public testing::Test
{
protected:
    void SetUp() override
    {
        m_globalMemory = projectm_eval_memory_buffer_create();
        m_context = projectm_eval_context_create(m_globalMemory, &m_globalRegisters);
        m_r = projectm_eval_context_register_variable(m_context, "r");
    }

    void TearDown() override
    {
        projectm_eval_context_destroy(m_context);
        projectm_eval_memory_buffer_destroy(m_globalMemory);
    }

    /** @brief Compiles and runs @p code once; "r" is reset to 0 first. */
    void Run(const char* code)
    {
        *m_r = 0;
        auto* handle = projectm_eval_code_compile(m_context, code);
        ASSERT_NE(handle, nullptr) << code << ": " << projectm_eval_get_error(m_context, nullptr, nullptr);
        projectm_eval_code_execute(handle);
        projectm_eval_code_destroy(handle);
    }

    struct projectm_eval_context* m_context{};
    projectm_eval_mem_buffer m_globalMemory{};
    PRJM_EVAL_F m_globalRegisters[100]{};
    PRJM_EVAL_F* m_r{};
};

// megabuf has 8388608 entries; the budget is four times that.
TEST_F(WorkBudgetTest, FourFullMemsetsFitTheBudgetAndTheFifthDoesNothing)
{
    Run("memset(0, 1, 8388608); memset(0, 2, 8388608); memset(0, 3, 8388608); memset(0, 4, 8388608);"
        "memset(0, 5, 8388608); r = megabuf(0);");
    EXPECT_EQ(*m_r, 4.0);
}

TEST_F(WorkBudgetTest, EachExecutionStartsWithAFullBudget)
{
    Run("memset(0, 1, 8388608); memset(0, 2, 8388608); memset(0, 3, 8388608); memset(0, 4, 8388608); memset(0, 5, 8388608);");
    Run("memset(0, 9, 8388608); r = megabuf(0);");
    EXPECT_EQ(*m_r, 9.0);
}

TEST_F(WorkBudgetTest, ThePartThatIsLeftIsStillWritten)
{
    // 3 * 8388608 + 8388000 entries are spent, 608 are left: the last memset writes entries 0..607.
    Run("memset(0, 1, 8388608); memset(0, 2, 8388608); memset(0, 3, 8388608);"
        "memset(0, 4, 8388000); memset(0, 5, 8388608); r = megabuf(607) * 10 + megabuf(608);");
    EXPECT_EQ(*m_r, 54.0);
}

TEST_F(WorkBudgetTest, ALoopAroundAMemsetIsBounded)
{
    // 1048576 * 8388608 writes without the budget: hours.
    const auto start = std::chrono::steady_clock::now();
    Run("loop(1048576, memset(0, 1, 8388608)); r = 1;");
    const auto elapsed = std::chrono::steady_clock::now() - start;
    EXPECT_EQ(*m_r, 1.0);
    EXPECT_LT(std::chrono::duration_cast<std::chrono::seconds>(elapsed).count(), 20);
}

TEST_F(WorkBudgetTest, ALoopAroundAMemcpyIsBounded)
{
    const auto start = std::chrono::steady_clock::now();
    Run("loop(1048576, memcpy(0, 4194304, 4194304)); r = 1;");
    const auto elapsed = std::chrono::steady_clock::now() - start;
    EXPECT_EQ(*m_r, 1.0);
    EXPECT_LT(std::chrono::duration_cast<std::chrono::seconds>(elapsed).count(), 20);
}

TEST_F(WorkBudgetTest, ACopyThatWritesNothingCostsNothing)
{
    // Destination at the end of megabuf: nothing fits, so nothing is charged. Five of these would
    // exhaust the budget if the requested count were charged; the memset after them must still run.
    Run("memcpy(8388608, 0, 8388608); memcpy(8388608, 0, 8388608); memcpy(8388608, 0, 8388608);"
        "memcpy(8388608, 0, 8388608); memcpy(8388608, 0, 8388608); memset(0, 7, 1); r = megabuf(0);");
    EXPECT_EQ(*m_r, 7.0);
}

TEST_F(WorkBudgetTest, OrdinaryLoopsAreNotCut)
{
    Run("r = 0; loop(1048576, r = r + 1);");
    EXPECT_EQ(*m_r, 1048576.0);
    Run("r = 0; loop(1000, loop(1000, r = r + 1));");
    EXPECT_EQ(*m_r, 1000000.0);
    Run("r = 0; loop(32, memset(r * 65536, r + 1, 65536); r = r + 1); r = megabuf(31 * 65536);");
    EXPECT_EQ(*m_r, 32.0);
}

TEST_F(WorkBudgetTest, NestedLoopsStopAtTheBudget)
{
    // 1048576 * 1048576 iterations of the body without the budget.
    Run("r = 0; loop(1048576, loop(1048576, r = r + 1));");
    EXPECT_GT(*m_r, 0.0);
    EXPECT_LE(*m_r, 33554432.0);
}

TEST_F(WorkBudgetTest, WhileLoopsCountAgainstTheBudget)
{
    // The while() alone would run 1048576 times per loop() iteration.
    Run("r = 0; loop(1048576, while(r = r + 1; 1));");
    EXPECT_GT(*m_r, 0.0);
    EXPECT_LE(*m_r, 33554432.0);
}

TEST_F(WorkBudgetTest, ConstantFoldingAtCompileTimeIsNotStarvedByThePreviousRun)
{
    Run("memset(0, 1, 8388608); memset(0, 2, 8388608); memset(0, 3, 8388608); memset(0, 4, 8388608); memset(0, 5, 8388608);"
        "loop(1048576, loop(1048576, r = r + 1));");
    // The budget is spent; compiling must still give a program that sees a fresh one.
    Run("r = 0; loop(10, r = r + 1);");
    EXPECT_EQ(*m_r, 10.0);
}
