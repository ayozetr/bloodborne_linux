// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// The few GoogleTest macros the tests brought from other projects use (TEST, EXPECT_*/ASSERT_*
// with a streamed message), so they build as plain programs like the other *-test targets,
// without GoogleTest in the build image. A failed EXPECT goes on; a failed ASSERT ends its test.
// The program's exit status is the number of failed tests (0: all passed).
#pragma once

#include <cstdio>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace GtestLite {

struct Test {
    const char* name;
    void (*run)();
};
inline std::vector<Test>& Tests() {
    static std::vector<Test> tests;
    return tests;
}
inline int& Failures() {
    static int failures = 0;
    return failures;
}

struct Failure {
    std::ostringstream message;
    Failure(const char* file, int line, const char* check) {
        message << file << ":" << line << ": failed: " << check;
    }
    template <typename T>
    Failure& operator<<(const T& value) {
        message << (first ? " (" : "") << value;
        first = false;
        return *this;
    }
    ~Failure() {
        std::fprintf(stderr, "%s%s\n", message.str().c_str(), first ? "" : ")");
        ++Failures();
    }
    bool first = true;
};
// `Voidify() = Failure(...) << ...`: = binds looser than <<, so the whole message is streamed
// first, and the expression is void (an ASSERT returns it).
struct Voidify {
    void operator=(const Failure&) const {}
};

inline int RunAll() {
    int failed = 0;
    for (const auto& test : Tests()) {
        const int before = Failures();
        test.run();
        const bool ok = Failures() == before;
        failed += !ok;
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", test.name);
    }
    std::printf("%zu tests, %d failed\n", Tests().size(), failed);
    return failed;
}

} // namespace GtestLite

#define GTEST_LITE_CHECK(ok, text, on_fail)                                                         \
    if (ok)                                                                                        \
        ;                                                                                          \
    else                                                                                           \
        on_fail ::GtestLite::Voidify() = ::GtestLite::Failure(__FILE__, __LINE__, text)

#define EXPECT_TRUE(c) GTEST_LITE_CHECK(static_cast<bool>(c), #c, )
#define EXPECT_FALSE(c) GTEST_LITE_CHECK(!static_cast<bool>(c), "!(" #c ")", )
#define EXPECT_EQ(a, b) GTEST_LITE_CHECK((a) == (b), #a " == " #b, )
#define EXPECT_NE(a, b) GTEST_LITE_CHECK((a) != (b), #a " != " #b, )
#define ASSERT_TRUE(c) GTEST_LITE_CHECK(static_cast<bool>(c), #c, return)
#define ASSERT_FALSE(c) GTEST_LITE_CHECK(!static_cast<bool>(c), "!(" #c ")", return)
#define ASSERT_EQ(a, b) GTEST_LITE_CHECK((a) == (b), #a " == " #b, return)

#define TEST(suite, name)                                                                          \
    static void suite##_##name();                                                                  \
    static const bool suite##_##name##_registered =                                                \
        (::GtestLite::Tests().push_back({#suite "." #name, suite##_##name}), true);                \
    static void suite##_##name()

#define GTEST_LITE_MAIN                                                                            \
    int main() { return ::GtestLite::RunAll() ? 1 : 0; }
