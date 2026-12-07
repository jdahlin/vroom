/*
 * pragma-operator.cpp: [ext:microsoft_pragma_operator]: MSVC's
 *
 *     __pragma ( pp-tokens_opt )
 *
 * which, unlike [cpp.pragma.op]'s _Pragma, takes the pragma's tokens as
 * they are, not in a string literal; the tokens up to the matching ) are
 * executed as a #pragma directive's and removed.
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

void Preprocessor::microsoft_define_dynamic_macros()
{
    define_dynamic("__pragma", DynamicMacro::MicrosoftPragma, false);
}

bool Preprocessor::microsoft_pragma_operator(const PreprocessingToken &name)
{
    PreprocessingToken t;
    if (!read_unexpanded(t) ||
        !is_operator(t, PreprocessingOpOrPunc::LeftParenthesis)) {
        quoted(
            diagnostics.issue(DiagnosticId::ErrPpExpectedAfter, name.location),
            name)
            << "'('";
        return true;
    }
    OwnedArray<PreprocessingToken> tokens;
    unsigned depth = 0;
    for (;;) {
        if (!read_unexpanded(t) ||
            t.kind == PreprocessingTokenKind::EndOfFile) {
            diagnostics.issue(DiagnosticId::ErrUnterminatedPragma,
                              name.location);
            return true;
        }
        if (is_operator(t, PreprocessingOpOrPunc::LeftParenthesis))
            depth++;
        else if (is_operator(t, PreprocessingOpOrPunc::RightParenthesis) &&
                 depth-- == 0)
            break;
        tokens.append(t);
    }
    pragma_end = t.location;
    execute_pragma(tokens.data(), tokens.size(), name.location);
    return true;
}

} // namespace cplusplus
