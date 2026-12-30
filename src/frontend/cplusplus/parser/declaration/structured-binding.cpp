/*
 * structured-binding.cpp: [dcl.struct.bind] Structured binding declarations,
 * the third alternative of [dcl.pre]/1's
 *
 *     simple-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ identifier-list ] initializer ;
 *
 * and of [stmt.iter]'s
 *
 *     for-range-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ identifier-list ]
 *
 * with [cpp.pre]'s
 *
 *     identifier-list:
 *         identifier
 *         identifier-list , identifier
 *
 * [dcl.struct.bind]/1: "A structured binding declaration introduces the
 * identifiers v0, v1, v2, ... of the identifier-list as names
 * ([basic.scope.declarative]) of structured bindings."  Which
 * decl-specifiers it may have is a semantic rule, [dcl.pre]/8: "If the
 * decl-specifier-seq contains any decl-specifier other than static,
 * thread_local, auto ([dcl.spec.auto]), or cv-qualifiers, the program is
 * ill-formed."
 *
 * Analysed: the variable e (/1), for each of /3 (arrays), /4 (tuple-like
 * types: std::tuple_size, get<i> found in E's associated namespaces,
 * std::tuple_element) and /5 (classes); a structured binding named
 * (structured_binding_use).  e of static storage duration (static, or at
 * namespace scope) for /3 with a ref-qualifier and /5 of E's own public
 * members.
 *
 * Not analysed: thread_local; with static storage duration an array copied
 * (/1), /4, and /5's members of a base or not public; /4's member get (a
 * member template, [temp.mem]) and a get only a hidden friend declares; a
 * structured binding of automatic storage duration named in a
 * lambda-expression ([expr.prim.lambda.capture]); /5's classes with
 * anonymous union members or virtual bases; C++26's constexpr.
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/* ref-qualifier_opt [ after a decl-specifier-seq: no declarator starts
   with [ ([dcl.attr.grammar]/7: [[ is an attribute-specifier's) */
bool Parser::structured_binding_follows()
{
    unsigned i = 0;
    if (at(PreprocessingOpOrPunc::Ampersand) ||
        at(PreprocessingOpOrPunc::AmpersandAmpersand))
        i = 1;
    return at(PreprocessingOpOrPunc::LeftBracket, i) &&
           !at(PreprocessingOpOrPunc::LeftBracket, i + 1);
}

/* [impl.clang] ptr-operators between the decl-specifier-seq and the [,
   which the analysis rejects ("declared type must be 'auto' or reference
   to 'auto'") */
bool Parser::structured_binding_after_pointers()
{
    /* (seen of the tokens for the operators * & &&: a [ after them) */
    unsigned i = 0;
    while (at(PreprocessingOpOrPunc::Star, i) ||
           at(PreprocessingOpOrPunc::Ampersand, i) ||
           at(PreprocessingOpOrPunc::AmpersandAmpersand, i))
        i++;
    if (!at_ptr_operator() ||
        (at_identifier(i) && !at(PreprocessingOpOrPunc::ColonColon, i + 1)))
        return false;
    TentativeParse attempt(*this);
    while (!failed() && at_ptr_operator()) {
        Derivation kind = Derivation::None;
        ptr_operator(&kind);
    }
    return !failed() && at(PreprocessingOpOrPunc::LeftBracket) &&
           at_identifier(1) &&
           (at(PreprocessingOpOrPunc::Comma, 2) ||
            at(PreprocessingOpOrPunc::RightBracket, 2));
}

/*
 * ref-qualifier_opt [ identifier-list ]: the tokens are added to the
 * caller's node, the identifier-list is a node when it has more than one
 * identifier or an attribute-specifier-seq.  Structured bindings are C++17's (P0217R3); in an earlier
 * edition they are clang's extension, which the analysis warns of.
 */
NodeIndex Parser::structured_binding_identifiers()
{
    if (!structured_binding_follows())
        while (!failed() && at_ptr_operator()) {
            Derivation kind = Derivation::None;
            ptr_operator(&kind);
        }
    if (!accept(PreprocessingOpOrPunc::Ampersand))
        accept(PreprocessingOpOrPunc::AmpersandAmpersand);
    add_token(); /* [ */
    size_t mark = begin_node();
    TokenIndex first = position;
    unsigned count = 0;
    bool attributed = false;
    /* [basic.scope.pdecl]/10: "The point of declaration of a structured
       binding is immediately after the identifier-list of the structured
       binding declaration." */
    /* ([ext:clang_empty_structured_binding]: none) */
    while (!at(PreprocessingOpOrPunc::RightBracket) || count) {
        /* [ext:clang_structured_binding_packs] */
        accept(PreprocessingOpOrPunc::Ellipsis);
        if (!at_identifier())
            return expected("an identifier", "dcl.struct.bind");
        names.declare(tokens.identifier(position), NameKind::Other);
        add_token();
        count++;
        /* [ext:clang_structured_binding_attributes] */
        attributed = attribute_specifier_seq() || attributed;
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::Comma))
            break;
    }
    if (count > 1 || attributed)
        finish_node(SyntaxKind::IdentifierList, mark, first);
    if (!accept(PreprocessingOpOrPunc::RightBracket))
        return expected("']' to end the identifier-list", "dcl.struct.bind");
    return 0;
}

} // namespace cplusplus

} // extern "C++"
