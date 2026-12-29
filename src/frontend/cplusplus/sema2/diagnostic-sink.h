/*
 * diagnostic-sink.h: where the analysis's diagnostics go.
 */
#pragma once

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

  protected:
    ~DiagnosticSink() = default;
};

} // namespace cplusplus::sema2
