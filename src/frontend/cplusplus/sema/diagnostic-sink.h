/*
 * diagnostic-sink.h: where the analysis's diagnostics go.
 */
#pragma once

namespace cplusplus::sema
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
        /* "did you mean": what to write for the token there; or the name
           nothing declares, which a library header may */
        const char *replacement = {};
        const char *undeclared = {};
    };
    virtual void report(const Report &made) = 0;

  protected:
    ~DiagnosticSink() = default;
};

} // namespace cplusplus::sema
