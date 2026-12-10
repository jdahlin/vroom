/*
 * linkage-specification.cpp: [dcl.link] Linkage specifications.
 *
 *     linkage-specification:
 *         extern string-literal { declaration-seq_opt }
 *         extern string-literal declaration
 *
 * The grammar is namespace-definition.cpp's.  [dcl.link]/2: "The string-literal
 * indicates the required language linkage. ... Every implementation shall
 * provide for linkage to functions written in the C programming language,
 * "C", and linkage to C++ functions, "C++"."  /5: "Linkage specifications
 * nest.  When linkage specifications nest, the innermost one determines
 * the language linkage."  /1: "the names of functions with external linkage
 * and variable names with external linkage" are the ones that have one; a
 * function or variable of C language linkage is named in the object file
 * by its identifier ([abi:mangling]: "entities with C linkage ... are not
 * mangled").
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

AnalysisResult SemanticAnalysis::linkage_specification(LinkageSpecification n)
{
    uint32_t k = 0;
    while (k < n.size() && !first_element(n.elements(k)).is_token())
        k++;
    if (n.size() < k + 3 || !first_element(n.elements(k + 1)).is_token()) {
        hold_names(n);
        return not_supported_because(
            n, "dcl.link", "a linkage-specification with no string-literal");
    }
    /* [dcl.link]/4: "A linkage-specification shall inhabit a namespace
       scope." */
    OwnedBuffer spelling;
    tokens.spelling(first_element(n.elements(k + 1)).token(), spelling.get());
    bool c = false;
    if (spelling.size() == 3 && !memcmp(spelling.data(), "\"C\"", 3))
        c = true;
    else if (!(spelling.size() == 5 &&
               !memcmp(spelling.data(), "\"C++\"", 5))) {
        /* [dcl.link]/2: "Use of a string-literal other than "C" or "C++" is
           conditionally-supported, with implementation-defined
           semantics." */
        hold_names(n);
        return not_supported_because(
            n, "dcl.link", R"(a language linkage other than "C" and "C++")");
    }
    OwnedArray<SyntaxRef> inner;
    bool braces = false;
    for (auto x : n.elements(k + 2)) {
        if (x.is_token()) {
            braces = true;
            continue;
        }
        if (x.is(SyntaxKind::DeclarationSeq)) {
            for (SyntaxElement y : x.elements()) {
                if (!y.is_token())
                    inner.append(y);
            }
            continue;
        }
        inner.append(x);
    }
    ScopedValue language(walk_state.c_language, c);
    ScopedValue without_braces(walk_state.linkage_without_braces, !braces);
    AnalysisResult result = AnalysisResult::WellFormed;
    for (SyntaxRef d : inner) {
        walk_state.current_declaration = d;
        bool parsed = parsed_completely(d);
        AnalysisResult r = AnalysisResult::NotParsed;
        if (parsed) {
            walk_state.linkage_direct_specifiers = !braces;
            r = declaration_by_kind(d);
            walk_state.linkage_direct_specifiers = false;
        }
        /* only the names of the declarations that were not analysed are
           held: a namespace-definition beside them is still known, and so
           is what it declares (declaration() holds the whole
           linkage-specification when it is refused as a whole) */
        if (r != AnalysisResult::WellFormed &&
            !(parsed && d.is(SyntaxKind::LinkageSpecification)))
            hold_names(d);
        result = worse(result, r);
    }
    walk_state.current_declaration = n;
    return result;
}

} // namespace cplusplus
