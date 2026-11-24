#pragma once

// Minimal dependency-free test harness. Register with RTX_TEST(name) { ... }.

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace rtx::test
{

struct TestCase
{
    const char* name;
    std::function<void()> fn;
};

inline std::vector<TestCase>& registry()
{
    static std::vector<TestCase> tests;
    return tests;
}

inline int& failures()
{
    static int count = 0;
    return count;
}

struct Registrar
{
    Registrar (const char* name, std::function<void()> fn) { registry().push_back ({ name, std::move (fn) }); }
};

inline void reportFailure (const char* file, int line, const std::string& message)
{
    ++failures();
    std::printf ("    FAILED %s:%d: %s\n", file, line, message.c_str());
}

} // namespace rtx::test

#define RTX_CONCAT_INNER(a, b) a##b
#define RTX_CONCAT(a, b) RTX_CONCAT_INNER (a, b)

#define RTX_TEST(name)                                                                       \
    static void RTX_CONCAT (rtxTest_, name)();                                               \
    static ::rtx::test::Registrar RTX_CONCAT (rtxReg_, name) (#name, RTX_CONCAT (rtxTest_, name)); \
    static void RTX_CONCAT (rtxTest_, name)()

#define RTX_CHECK(cond)                                                                      \
    do { if (! (cond)) ::rtx::test::reportFailure (__FILE__, __LINE__, #cond); } while (false)

#define RTX_CHECK_NEAR(a, b, tol)                                                            \
    do {                                                                                     \
        const double rtxA_ = static_cast<double> (a), rtxB_ = static_cast<double> (b);       \
        if (! (std::fabs (rtxA_ - rtxB_) <= (tol)))                                          \
            ::rtx::test::reportFailure (__FILE__, __LINE__,                                  \
                std::string (#a " ~= " #b "  (") + std::to_string (rtxA_) + " vs "           \
                + std::to_string (rtxB_) + ", tol " + std::to_string (tol) + ")");          \
    } while (false)
