#include "check.h"

#include <cstdlib>
#include <cstring>
#include <exception>

// Without arguments every test; "<text>": those with it in the name; "<k> <n>": every n-th from the k-th on, to run n processes side by side (each needs its
// own TEMP, the tests write to fixed names there).
int main(int argc, char** argv) {
    const int k = argc == 3 ? std::atoi(argv[1]) : 0, n = argc == 3 ? std::atoi(argv[2]) : 1;
    int at = 0;
    for (auto& [name, fn] : TestRegistry()) {
        if (at++ % n != k || (argc == 2 && !std::strstr(name, argv[1]))) continue;
        const int before = g_failures;
        try {
            fn();
        } catch (const std::exception& e) {
            std::fprintf(stderr, "%s threw: %s\n", name, e.what());
            ++g_failures;
        }
        std::printf("%s %s\n", g_failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
