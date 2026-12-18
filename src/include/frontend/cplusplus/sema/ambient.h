/*
 * sema/ambient.h: the thread-local read-only SemanticAnalysis binding
 * (doc/SEP-1.md S1).
 *
 * Narrow exception to the sema TLS rule: one zero-initialized pointer to the
 * active const SemanticAnalysis on this thread, hidden behind private static
 * storage.  Bound only at execution boundaries via a single-return wrapper
 * (no nontrivial destructor across longjmp) and restored on every normal and
 * longjmp exit.  No mutable accessor is provided.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_AMBIENT_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_AMBIENT_H

#include <type_traits>
#include "common/attributes.h"

namespace cplusplus
{
class SemanticAnalysis;
} // namespace cplusplus

extern "C" {
const void *cplusplus_analysis_binding_save(void);
void cplusplus_analysis_binding_restore(const void *saved);
}

namespace cplusplus::sema
{

VNORETURN VCOLD void missing_active_analysis();

/* Private execution-boundary access token; only execution boundaries and
   isolation tests construct or use it. */
struct AnalysisBoundary {
    template <class Fn>
    static decltype(auto) with(const SemanticAnalysis &analysis, Fn &&fn);
    static const void *save();
    static void restore(const void *saved);
};

class AmbientAnalysis
{
    static constinit thread_local const SemanticAnalysis *current;

    static const SemanticAnalysis *get()
    {
        return current;
    }
    static void set(const SemanticAnalysis *analysis)
    {
        current = analysis;
    }

    friend inline const SemanticAnalysis &current_analysis();
    friend struct AnalysisBoundary;
};

inline const SemanticAnalysis &current_analysis()
{
    const SemanticAnalysis *analysis = AmbientAnalysis::get();
    if (!analysis) [[unlikely]]
        missing_active_analysis();
    return *analysis;
}

inline const void *AnalysisBoundary::save()
{
    return AmbientAnalysis::get();
}

inline void AnalysisBoundary::restore(const void *saved)
{
    AmbientAnalysis::set(static_cast<const SemanticAnalysis *>(saved));
}

template <class Fn>
decltype(auto) AnalysisBoundary::with(const SemanticAnalysis &analysis, Fn &&fn)
{
    const SemanticAnalysis *previous = AmbientAnalysis::get();
    AmbientAnalysis::set(&analysis);
    if constexpr (std::is_void_v<decltype(fn())>) {
        fn();
        AmbientAnalysis::set(previous);
    } else {
        auto result = fn();
        AmbientAnalysis::set(previous);
        return result;
    }
}

} // namespace cplusplus::sema

#endif
