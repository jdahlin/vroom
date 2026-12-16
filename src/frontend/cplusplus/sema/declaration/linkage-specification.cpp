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
    /* the token's text: literals to be concatenated ([lex.phases], phase 6), each
       without its quotes, a raw one without its delimiters: extern
       R"(C++)", extern "C" "++" */
    OwnedBuffer spelling;
    tokens.spelling(first_element(n.elements(k + 1)).token(), spelling.get());
    std::array<char, 4> named = {};
    size_t length = 0;
    const char *text = spelling.data();
    size_t size = spelling.size();
    for (size_t at = 0; at < size;) {
        bool raw = text[at] == 'R';
        if (raw)
            at++;
        /* [impl.clang] an encoding prefix is ignored with a warning */
        if (at < size && (text[at] == 'u' || text[at] == 'U' ||
                          text[at] == 'L' || text[at] == '8')) {
            at++;
            continue;
        }
        if (at >= size || text[at] != '"') {
            /* (space between literals; an encoding prefix or a suffix is
               no language's name) */
            if (at < size && text[at] != ' ')
                length = named.size();
            at++;
            continue;
        }
        size_t first = at + 1, delimiter = 0;
        if (raw) {
            while (first + delimiter < size && text[first + delimiter] != '(')
                delimiter++;
            first += delimiter + 1;
        }
        size_t last = first;
        while (last < size &&
               !(text[last] == '"' &&
                 (!raw || (text[last - delimiter - 1] == ')' &&
                           !memcmp(&text[last - delimiter],
                                   &text[first - delimiter - 1], delimiter)))))
            last++;
        size_t end = last;
        if (raw)
            end -= delimiter + 1;
        for (size_t i = first; i < end && length < named.size(); i++)
            named[length++] = text[i];
        at = last + 1;
    }
    bool c = false;
    if (length == 1 && named[0] == 'C')
        c = true;
    else if (!(length == 3 && !memcmp(named.data(), "C++", 3))) {
        /* [dcl.link]/2: "Use of a string-literal other than "C" or "C++" is
           conditionally-supported, with implementation-defined
           semantics." */
        /* (clang supports none: "unknown linkage language") */
        hold_names(n);
        return ill_formed(n, R"(unknown linkage language)", "dcl.link");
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
    ScopedValue language(c_language, c);
    ScopedValue without_braces(linkage_without_braces, !braces);
    AnalysisResult result = AnalysisResult::WellFormed;
    for (SyntaxRef d : inner) {
        current_declaration = d;
        bool parsed = parsed_completely(d);
        AnalysisResult r = AnalysisResult::NotParsed;
        if (parsed) {
            linkage_direct_specifiers = !braces;
            r = declaration_by_kind(d);
            linkage_direct_specifiers = false;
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
    current_declaration = n;
    return result;
}

} // namespace cplusplus
