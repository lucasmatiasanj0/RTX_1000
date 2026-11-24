#include "TestHarness.h"

#include <cstdio>
#include <cstring>

int main (int argc, char** argv)
{
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int run = 0;

    for (auto& t : rtx::test::registry())
    {
        if (filter != nullptr && std::strstr (t.name, filter) == nullptr)
            continue;

        const int before = rtx::test::failures();
        t.fn();
        ++run;
        std::printf ("%s %s\n", rtx::test::failures() == before ? "[ OK ]" : "[FAIL]", t.name);
    }

    std::printf ("\n%d test(s), %d failure(s)\n", run, rtx::test::failures());
    return rtx::test::failures() == 0 && run > 0 ? 0 : 1;
}
