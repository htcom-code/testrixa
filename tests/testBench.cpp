//
//  testBench.cpp
//  testrixa
//
//  The measure phase's arithmetic and its call-count contract.
//
//  The statistics are checked on fixed inputs in the basic phase, where the
//  answer is known exactly. The call counts are checked in the measure phase
//  through real CHECK_TIME_* calls, because "exactly N calls" is a promise
//  about the macros, not about bench::run in isolation.
//

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include <testrixa/testrixa.h>

namespace {

unsigned g_calls = 0;

unsigned countCall() { return ++g_calls; }

} // namespace

TESTCASE_BEGIN(testBench)

TESTCASE_BASIC(testBench) {
    using namespace testrixa::bench;

    TESTCASE_GROUP_START(MEDIAN_OF_AN_ODD_COUNT_IS_THE_MIDDLE) {
        const Stats s = summarize({5.0, 1.0, 3.0});
        CHECK(s.median == 3.0);
        CHECK(s.min == 1.0);
        CHECK(s.max == 5.0);
        CHECK_SAME(s.epochs, 3u);
    } TESTCASE_GROUP_END(MEDIAN_OF_AN_ODD_COUNT_IS_THE_MIDDLE)

    TESTCASE_GROUP_START(MEDIAN_OF_AN_EVEN_COUNT_IS_THE_MEAN_OF_THE_MIDDLE_TWO) {
        const Stats s = summarize({4.0, 1.0, 3.0, 2.0});
        CHECK(s.median == 2.5);
    } TESTCASE_GROUP_END(MEDIAN_OF_AN_EVEN_COUNT_IS_THE_MEAN_OF_THE_MIDDLE_TWO)

    TESTCASE_GROUP_START(AN_OUTLIER_DOES_NOT_MOVE_THE_RESULT) {
        // The reason for the median: the old arithmetic mean of these is 109,
        // eleven times the real cost, because of one interrupted epoch.
        const Stats s = summarize({10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 1000});
        CHECK(s.median == 10.0);
        CHECK(s.errPct == 0.0);
        CHECK(s.max == 1000.0);
    } TESTCASE_GROUP_END(AN_OUTLIER_DOES_NOT_MOVE_THE_RESULT)

    TESTCASE_GROUP_START(ERROR_IS_THE_MEDIAN_ABSOLUTE_PERCENT_DEVIATION) {
        // deviations from 100: 10%, 0%, 10%, 20%, 0% -> sorted 0,0,10,10,20
        const Stats s = summarize({90, 100, 110, 120, 100});
        CHECK(s.median == 100.0);
        CHECK(s.errPct > 9.999 && s.errPct < 10.001);
    } TESTCASE_GROUP_END(ERROR_IS_THE_MEDIAN_ABSOLUTE_PERCENT_DEVIATION)

    TESTCASE_GROUP_START(NO_SAMPLES_IS_ZERO_NOT_A_CRASH) {
        const Stats s = summarize({});
        CHECK(s.median == 0.0);
        CHECK_SAME(s.epochs, 0u);
    } TESTCASE_GROUP_END(NO_SAMPLES_IS_ZERO_NOT_A_CRASH)

    TESTCASE_GROUP_START(THE_CLOCK_RESOLUTION_IS_MEASURED) {
        const double r = clockResolutionNs();
        CHECK(r > 0.0);
        CHECK(r < 1e7);   // under 10 ms: any clock a benchmark can use
    } TESTCASE_GROUP_END(THE_CLOCK_RESOLUTION_IS_MEASURED)

    TESTCASE_GROUP_START(A_TSV_CELL_CANNOT_SPLIT_A_ROW) {
        CHECK_SAME(Records::cell("a\tb\nc\rd"), std::string("a b c d"));
    } TESTCASE_GROUP_END(A_TSV_CELL_CANNOT_SPLIT_A_ROW)

    TESTCASE_RETURN
}

TESTCASE_MEASURE(testBench) {
    using namespace testrixa::bench;

    TESTCASE_GROUP_START(FORCED_IS_EXACTLY_THAT_MANY_CALLS) {
        g_calls = 0;
        (void)CHECK_TIME_FUNCTION_FORCE("forced 30", 30, countCall);
        CHECK_SAME(g_calls, 30u);
        CHECK(Records::all().back().stats.fixed);
        CHECK_SAME(Records::all().back().stats.calls, (std::uint64_t)30);
        // A couple of nanoseconds over 2-3 calls per epoch is below what the
        // clock can see; the report has to say so instead of claiming 0% error.
        CHECK(Records::all().back().stats.clockLimited);
    } TESTCASE_GROUP_END(FORCED_IS_EXACTLY_THAT_MANY_CALLS)

    TESTCASE_GROUP_START(FORCED_ONE_IS_ONE_CALL) {
        g_calls = 0;
        (void)CHECK_TIME_FUNCTION_FORCE("forced 1", 1, countCall);
        CHECK_SAME(g_calls, 1u);
        CHECK_SAME(Records::all().back().stats.epochs, 1u);
    } TESTCASE_GROUP_END(FORCED_ONE_IS_ONE_CALL)

    TESTCASE_GROUP_START(AUTOMATIC_COUNTS_EVERY_CALL_IT_MAKES) {
        // Under -t=N this is fixed too, so the count is checked against what
        // the record says rather than against a constant.
        g_calls = 0;
        (void)CHECK_TIME_FUNCTION_DESC("automatic", countCall);
        const Stats& s = Records::all().back().stats;
        CHECK_SAME(s.calls, (std::uint64_t)g_calls);
        if (!TEST::timesExplicit()) {
            CHECK(!s.fixed);
            CHECK_SAME(s.epochs, (unsigned)TRX_BENCH_EPOCHS);
            CHECK(g_calls > (unsigned)TRX_BENCH_EPOCHS);
        }
    } TESTCASE_GROUP_END(AUTOMATIC_COUNTS_EVERY_CALL_IT_MAKES)

    TESTCASE_GROUP_START(THE_RETURNED_VALUE_IS_THE_FIRST_CALLS) {
        // The first call is kept out of the timing, and it is the one whose
        // value the macro hands back -- later values go to the sink.
        g_calls = 0;
        auto result = CHECK_TIME_FUNCTION_FORCE("first value", 5, countCall);
        CHECK_SAME(TUPLE_SECOND(result), 1u);
    } TESTCASE_GROUP_END(THE_RETURNED_VALUE_IS_THE_FIRST_CALLS)

    TESTCASE_GROUP_START(THE_TSV_REPORT_HAS_A_HEADER_AND_A_ROW_PER_MEASUREMENT) {
        const std::string path = "testBench_report.tsv";
        CHECK(Records::writeTsv(path));
        std::ifstream in(path.c_str());
        std::string header;
        std::getline(in, header);
        unsigned rows = 0;
        for (std::string line; std::getline(in, line); ) rows++;
        in.close();
        std::remove(path.c_str());

        CHECK_SAME(header.compare(0, 25, "suite\tgroup\tname\tmedian_n"), 0);
        CHECK_SAME(rows, (unsigned)Records::all().size());
    } TESTCASE_GROUP_END(THE_TSV_REPORT_HAS_A_HEADER_AND_A_ROW_PER_MEASUREMENT)

    TESTCASE_RETURN
}

TESTCASE_END(testBench)
