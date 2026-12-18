/*
 * sema/ambient.h: the thread-local read-only SemanticAnalysis binding
 * (doc/SEP-1.md S1).
 *
 * Narrow exception to the sema TLS rule: one zero-initialized pointer to the
 * active const SemanticAnalysis on this thread.  Bound only at execution
 * boundaries and restored on every normal and longjmp exit.  No mutable
 * accessor is provided.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_AMBIENT_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_AMBIENT_H

#include "common/attributes.h"

namespace cplusplus
{
class SemanticAnalysis;
} // namespace cplusplus

namespace cplusplus::sema
{

extern constinit thread_local const SemanticAnalysis *active_analysis;

VNORETURN VCOLD void missing_active_analysis();

inline const SemanticAnalysis &current_analysis()
{
    const SemanticAnalysis *analysis = active_analysis;
    if (!analysis) [[unlikely]]
        missing_active_analysis();
    return *analysis;
}

/* Execution-boundary binding: saves the previous active analysis, installs
   the new one, and restores the previous one on scope exit. */
class AnalysisBinding
{
  public:
    explicit AnalysisBinding(const SemanticAnalysis &analysis)
        : previous(active_analysis)
    {
        active_analysis = &analysis;
    }
    ~AnalysisBinding()
    {
        active_analysis = previous;
    }
    AnalysisBinding(const AnalysisBinding &) = delete;
    AnalysisBinding &operator=(const AnalysisBinding &) = delete;

  private:
    const SemanticAnalysis *previous;
};

} // namespace cplusplus::sema

#endif
