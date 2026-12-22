#pragma once
#include <cstddef>
#include <functional>

namespace ubeconv {

// Runs f(0) ... f(n - 1) on several threads, in any order. The first exception is rethrown here once all threads have
// stopped. Called from inside another ParallelFor it runs on the calling thread.
void ParallelFor(std::size_t n, const std::function<void(std::size_t)>& f);

}  // namespace ubeconv
