// skynet_tests' entry: doctest runs the TEST_CASEs the test files register.
//
//   a check failed           ─► doctest's result (1)
//   no test case matched     ─► 1 (a renamed suite would pass CTest unseen)
//   all passed               ─► 0, "all skynet tests passed"
//
// doctest's options pass through: --test-suite=<name>, --test-case=<name>,
// --list-test-cases, ...

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <cstdio>
#include <cstdlib>

namespace {

/// How many test cases the filters let through.
unsigned matched_cases = 0;

/// Notes the run's numbers; reports nothing itself.
struct RunCounter : doctest::IReporter {
    explicit RunCounter(const doctest::ContextOptions&) {}

    void test_run_end(const doctest::TestRunStats& stats) override {
        matched_cases = stats.numTestCasesPassingFilters;
    }

    void report_query(const doctest::QueryData&) override {}
    void test_run_start() override {}
    void test_case_start(const doctest::TestCaseData&) override {}
    void test_case_reenter(const doctest::TestCaseData&) override {}
    void test_case_end(const doctest::CurrentTestCaseStats&) override {}
    void test_case_exception(const doctest::TestCaseException&) override {}
    void subcase_start(const doctest::SubcaseSignature&) override {}
    void subcase_end() override {}
    void log_assert(const doctest::AssertData&) override {}
    void log_message(const doctest::MessageData&) override {}
    void test_case_skipped(const doctest::TestCaseData&) override {}
};

}  // namespace

REGISTER_LISTENER("skynet_run_counter", 1, RunCounter);

int main(int argc, char** argv) {
    // The checks on the game's data return early without it.
    const char* data = std::getenv("SKYNET_TEST_DATA");
    if (data == nullptr || *data == '\0') {
        std::printf("SKYNET_TEST_DATA not set: game data checks skipped\n");
    }

    doctest::Context context(argc, argv);
    const int result = context.run();

    // --list-test-cases, --help and the like ran nothing.
    if (context.shouldExit() || result != 0) {
        return result;
    }

    if (matched_cases == 0) {
        std::printf("no skynet test case matched the filters\n");
        return 1;
    }

    std::printf("all skynet tests passed\n");
    return 0;
}
