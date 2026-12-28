/*
 * diagnostic-sink.h: where the analysis's diagnostics go.
 */
#pragma once

#include "frontend/cplusplus/cplusplus.h"

namespace cplusplus::sema2
{

/* who shows the diagnostics: the toolchain's engine (diag/), which quotes the
   source, counts them and writes the formats asked for (driver/) */
class DiagnosticSink
{
  public:
    struct Report {
        DiagnosticSeverity severity = DiagnosticSeverity::Error;
        SourceLocation at{};
        const char *message = "";
        /* the -W group ("": none), and that -Werror made it an error */
        const char *group = "";
        bool promoted = false;
    };
    virtual void report(const Report &made) = 0;
    /* [impl.clang] -ferror-limit: a fatal error was reported, after which
       nothing is shown and analysis has nothing to go on for */
    virtual bool stopped() const
    {
        return false;
    }

  protected:
    ~DiagnosticSink() = default;
};

} // namespace cplusplus::sema2
