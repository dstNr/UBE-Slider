#pragma once
#include <cmath>
#include <cstdio>
#include <functional>
#include <utility>
#include <vector>

inline int g_failures = 0;

inline std::vector<std::pair<const char*, std::function<void()>>>& TestRegistry() {
    static std::vector<std::pair<const char*, std::function<void()>>> r;
    return r;
}

struct TestRegistrar {
    TestRegistrar(const char* name, std::function<void()> fn) { TestRegistry().emplace_back(name, std::move(fn)); }
};

#define TEST(name)                                          \
    static void name();                                     \
    static TestRegistrar registrar_##name(#name, name);     \
    static void name()

// Active in every build type, unlike assert().
#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "%s:%d CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                                                \
        }                                                                                \
    } while (0)

#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))
