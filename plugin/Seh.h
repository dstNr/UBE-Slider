#pragma once
// Crash guard for nifly-backed work on user-installed files (AutoConvert, Figure).

#include <Windows.h>
#include <malloc.h>

#include <exception>
#include <functional>
#include <string>

namespace UBEComp {

    // No C++ objects with destructors in this frame: __try cannot coexist with unwinding.
    inline bool SehGuard(void (*fn)(void*), void* ctx) {
        __try {
            fn(ctx);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            if (GetExceptionCode() == EXCEPTION_STACK_OVERFLOW) _resetstkoflw();  // restore the guard page
            return false;
        }
    }

    // Runs nifly-backed work: false with `error` on a C++ exception or a crash (access violation) inside.
    // No locks may be held in `fn`: a structured exception skips destructors under /EHsc.
    inline bool Guarded(const std::function<void()>& fn, std::string& error) {
        struct Ctx {
            const std::function<void()>* fn;
            std::string* error;
            bool threw;
        } ctx{&fn, &error, false};
        const bool noCrash = SehGuard(
            [](void* p) {
                auto& c = *static_cast<Ctx*>(p);
                try {
                    (*c.fn)();
                } catch (const std::exception& e) {
                    *c.error = e.what();
                    c.threw = true;
                } catch (...) {
                    *c.error = "unknown exception";
                    c.threw = true;
                }
            },
            &ctx);
        if (!noCrash) error = "crash in converter (SEH)";
        return noCrash && !ctx.threw;
    }
}
