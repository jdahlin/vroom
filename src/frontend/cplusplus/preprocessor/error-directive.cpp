/*
 * error-directive.cpp: [cpp.error] Error directive, and C++23's #warning
 * (P2437R1), [ext.clang] in every edition.
 *
 * [cpp.error]/1: "A preprocessing directive of the form # error
 * pp-tokens_opt new-line causes the implementation to produce a diagnostic
 * message that includes the specified sequence of preprocessing tokens, and
 * renders the program ill-formed."
 */
#include "../cplusplus-internal.h"

namespace cplusplus
{

/* the rest of the directive's logical line as written (phases 1 and 2
   applied), [impl.clang] as clang's message has it: its characters, comments included,
   leading spaces removed */
void Preprocessor::rest_of_line(SourceLocation from, OwnedBuffer &out)
{
    Optional<const SourceFiles::Entry &> e = files.find(from);
    out.clear();
    if (!e)
        return;
    for (uint32_t at = from - e->base;;) {
        Lexer::TranslationCharacter c = e->lex.peek(at);
        if (!c.extent || c.character == '\n' || c.character == '\r')
            break;
        if (out.size() || c.character != ' ')
            common::buffer_append(out.get(), &c.character, 1);
        at += c.extent;
    }
}

void Preprocessor::directive_error(const PreprocessingToken &name, bool warning)
{
    /* C++23's; [ext:clang_later_edition_features] before */
    DiagnosticId id = DiagnosticId::ErrPpHashError;
    if (warning) {
        DiagnosticId edition = DiagnosticId::ExtPpWarningDirective;
        if (behavior.has(LanguageFeature::WarningDirective))
            edition = DiagnosticId::WarnCxx23CompatWarningDirective;
        diagnostics.issue(edition, name.location) << 1;
        id = DiagnosticId::PpHashWarning;
    }
    OwnedBuffer message;
    rest_of_line(name.location + name.extent, message);
    diagnostics.issue(id, name.location).text(message.data(), message.size());
    DiagnosticsSuppressed quiet(diagnostics);
    skip_rest_of_directive();
}

} // namespace cplusplus
