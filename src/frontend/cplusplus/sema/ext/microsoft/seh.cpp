/*
 * seh.cpp: [ext:microsoft_seh] the analysis of structured exception
 * handling's statements (MSVC's try-except and try-finally statements,
 * clang's ActOnSEHTryBlock and ActOnSEHLeaveStmt).
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* [impl.clang] __try is a Windows target's ("SEH '__try' is not supported
   on this target" elsewhere, whatever the statement holds); on one, it is
   not analysed: its lowering is Windows x64's, paused */
AnalysisResult
SemanticAnalysis::microsoft_seh_try_statement(MicrosoftSehTryStatement n)
{
    if (!tokens.files.behavior.seh_try)
        return ill_formed_at_token(n.first_token(),
                                   "SEH '__try' is not supported on this "
                                   "target",
                                   "ext.microsoft");
    return not_supported_because(n, "ext.microsoft",
                                 "a __try statement (Windows targets only)");
}

/* [impl.clang] __leave leaves the innermost __try of the function, and
   there is none here: an enclosing __try has been refused already */
AnalysisResult
SemanticAnalysis::microsoft_seh_leave_statement(MicrosoftSehLeaveStatement n)
{
    return ill_formed_at_token(n.first_token(),
                               "'__leave' statement not in __try block",
                               "ext.microsoft");
}

} // namespace cplusplus
