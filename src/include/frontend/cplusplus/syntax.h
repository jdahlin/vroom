/*
 * syntax.h: typed views of the syntax tree (parse.h's syntax_tree).
 *
 * The tree stores every node the same way: a kind, and its children in the
 * order of the alternative of the grammar that matched.  A view names a
 * node's parts after the standard's grammar instead of indexing children:
 *
 *     auto body = n.function_definition().function_body();
 *     if (body.deleted()) ...
 *
 * Nothing is stored in the tree or allocated for a view.  SyntaxRef is the
 * untyped handle.  The views are generated (syntax-view-declarations.h
 * and syntax-views.h, by vtest --gen syntax-views, from the grammar):
 *
 *   - one per node kind, CamelCase (FunctionDefinition), with an accessor
 *     per nonterminal of its productions whose kind tells its position
 *     (decl_specifier_seq(), declarator(), function_body());
 *   - one per nonterminal whose positions hold nodes of several kinds (a
 *     sum: Declaration is a FunctionDefinition, a SimpleDeclaration, ...),
 *     with visit(), and a range of the elements for a list (X-seq, X-list);
 *   - SyntaxRef::name() per nonterminal: the node as that view.
 *
 * Handles.  A view is a node index (4 bytes) that reads through the
 * thread's current SyntaxContext (syntax_ambient, set by SyntaxScope while
 * a semantic_analysis, or the declarator claims, lives): a record holds
 * one, a function takes and returns one, nothing makes a view of a node
 * index.  ast::node (parse.h) is the raw index the parser and the tree
 * work with; a view converts to it and from it.  A node and a token
 * (token_index) are different types: neither converts to an integer, or to
 * the other, without saying so.
 *
 * An empty view (the node is of another kind, or absent) answers every
 * question with "none" (no child, false), so a chain needs no test between
 * its steps.  What the grammar does not tell (questions about tokens, a
 * position two nonterminals of one kind share) is hand-written below, in
 * SyntaxExtra<View>, which each generated view derives from.
 */
#ifndef VCC_CPLUSPLUS_SYNTAX_H
#define VCC_CPLUSPLUS_SYNTAX_H

#include <array>
#include <utility>
#ifdef VCC_CHECK_SYNTAX_VIEWS
#include <source_location>
#endif

#include "common/fail.h"
#include "frontend/cplusplus/parse.h"
#include "frontend/cplusplus/syntax-view-declarations.h"
#include "common/span.h"

namespace cplusplus
{

/* where a view was asked for, for -DVCC_CHECK_SYNTAX_VIEWS alone to say:
   nothing otherwise, as every conversion to a view has one */
#ifdef VCC_CHECK_SYNTAX_VIEWS
using SyntaxPlace = std::source_location;
#else
struct SyntaxPlace {
    static constexpr SyntaxPlace current()
    {
        return {};
    }
};
#endif

/* what a view reads: the tree, its tokens, and the parser's keyword
   table (parser::keyword_of) */
struct SyntaxContext {
    SyntaxContext(const SyntaxTree &tree, TokenStream &tokens, const Parser &p)
        : tree(tree), tokens(tokens), p(p), nodes(tree.node_data()),
          child_lists(tree.child_data())
    {
    }
    const SyntaxTree &tree;
    TokenStream &tokens;
    const Parser &p;
    /* the tree's two arrays, read directly (the tree is complete when a
       context is made: its arrays must not move while one is in use) */
    const SyntaxNode *nodes;
    const SyntaxChild *child_lists;
};

/* the context the views read with: the thread's current analysis' (a view
   carries no context of its own, so it is 4 bytes and can be stored) */
inline constinit thread_local Optional<const SyntaxContext &> syntax_ambient;

/* makes ctx the thread's context for as long as it lives */
class SyntaxScope
{
  public:
    explicit SyntaxScope(const SyntaxContext &ctx) : saved(syntax_ambient)
    {
        syntax_ambient = ctx;
    }
    /* ... or none (a parse while the analysis' arrays may move) */
    explicit SyntaxScope(NoneT) : saved(syntax_ambient)
    {
        syntax_ambient = none_value;
    }
    ~SyntaxScope()
    {
        syntax_ambient = saved;
    }
    SyntaxScope(const SyntaxScope &) = delete;
    SyntaxScope &operator=(const SyntaxScope &) = delete;

  private:
    Optional<const SyntaxContext &> saved;
};

/* (whether a view converts to a sum, syntax_converts<From, To>:
   syntax-view-declarations.h) */

/* whether kind k is in the set of kinds bits (one bit per SyntaxKind) */
template <size_t Words>
inline bool syntax_kind_in(SyntaxKind k,
                           const std::array<uint64_t, Words> &bits)
{
    auto i = static_cast<uint32_t>(k);
    return (bits[i / 64] >> (i % 64)) & 1;
}

class SyntaxElement;
class SyntaxElements;
class SyntaxItems;

/* (SyntaxRefViews: name() per nonterminal, the node as that view;
   syntax-view-declarations.h) */
class SyntaxRef : public SyntaxRefViews
{
  public:
    constexpr SyntaxRef() = default;
    explicit SyntaxRef(SyntaxChild c)
    {
        if (!c.is_token())
            n = NodeIndex(c.index());
    }
    /* a node of the thread's tree (or none: 0) */
    explicit constexpr SyntaxRef(NodeIndex n) : n(n)
    {
    }
    constexpr SyntaxRef(int zero)
    {
        if (zero != 0)
            literal_zero_required();
    }

    friend bool operator==(const SyntaxRef &a, const SyntaxRef &b)
    {
        return a.n == b.n;
    }
    friend bool operator!=(const SyntaxRef &a, const SyntaxRef &b)
    {
        return a.n != b.n;
    }
    friend bool operator==(const SyntaxRef &a, NodeIndex b)
    {
        return a.n == b;
    }
    friend bool operator==(NodeIndex a, const SyntaxRef &b)
    {
        return a == b.n;
    }
    friend bool operator!=(const SyntaxRef &a, NodeIndex b)
    {
        return a.n != b;
    }
    friend bool operator!=(NodeIndex a, const SyntaxRef &b)
    {
        return a != b.n;
    }
    friend bool operator<(const SyntaxRef &a, const SyntaxRef &b)
    {
        return a.n < b.n;
    }
    friend bool operator>(const SyntaxRef &a, const SyntaxRef &b)
    {
        return a.n > b.n;
    }
    /* false for an empty view, or a token */
    explicit operator bool() const
    {
        return n != 0;
    }
    /* the node (0 for an empty view): a view goes wherever a node_index
       does, so a function can take a view before its callees do */
    operator NodeIndex() const
    {
        return n;
    }
    NodeIndex index() const
    {
        return n;
    }
    SyntaxChild child() const
    {
        if (!n)
            return {};
        return SyntaxChild::node(n);
    }
    SyntaxKind kind() const
    {
        return node().kind;
    }
    uint32_t size() const
    {
        if (!n)
            return 0;
        return node().child_count;
    }
    /* the node's tokens: [first_token(), end_token()) */
    TokenIndex first_token() const
    {
        return node().first_token;
    }
    TokenIndex end_token() const
    {
        return node().end_token;
    }
    /* the i-th child, a node or a token; {} past the end */
    SyntaxElement operator[](uint32_t i) const;
    /* the last child ({} without one) */
    SyntaxElement back() const;
    /* every child, nodes and tokens, in order */
    SyntaxElements elements() const;
    /* the children from the first-th on: for (auto c : x.elements(1)) */
    SyntaxElements elements(uint32_t first) const;
    bool is(SyntaxKind k) const
    {
        return n && node().kind == k;
    }
    /* whether the node is of one of the kinds */
    template <class... K> bool is(SyntaxKind k, SyntaxKind k2, K... more) const
    {
        return is(k) || is(k2, more...);
    }
    /* what the parser recorded of the node (false for an empty view) */
    bool has(SyntaxFact fact) const
    {
        return n && node().facts.has(fact);
    }
    /* whether child c is a node of kind k */
    bool is(SyntaxChild c, SyntaxKind k) const
    {
        return !c.is_token() && c.index() &&
               syntax_ambient->nodes[c.index()].kind == k;
    }
    /* whether child c is the keyword k */
    bool is_keyword(SyntaxChild c, StandardKeyword k) const
    {
        return c.is_token() &&
               syntax_ambient->p.keyword_of(
                   syntax_ambient->tokens[TokenIndex{c.index()}]) == k;
    }
    bool is_punctuator(SyntaxChild c, PreprocessingOpOrPunc op) const
    {
        if (!c.is_token())
            return false;
        const Token &t = syntax_ambient->tokens[TokenIndex{c.index()}];
        return t.kind == TokenKind::OperatorOrPunctuator && t.op_or_punc == op;
    }

  protected:
    /* (its accessors read the node through as()) */
    friend struct SyntaxRefViews;
    const SyntaxNode &node() const
    {
        return syntax_ambient->nodes[n.index()];
    }
    const SyntaxChild *children() const
    {
        return syntax_ambient->child_lists +
               syntax_ambient->nodes[n.index()].first_child;
    }
    /* this node as view T, {} if it is of another kind */
    template <class T> T as() const
    {
        if (!n || !T::accepts(node().kind))
            return {};
        return T(n);
    }
    /* the first child that is a node of view T, {} if none */
    template <class T> T first() const
    {
        for (uint32_t i = 0; i < size(); i++) {
            SyntaxChild c = children()[i];
            if (!c.is_token() && c.index() &&
                T::accepts(syntax_ambient->nodes[c.index()].kind))
                return T(NodeIndex(c.index()));
        }
        return {};
    }
    /* the first child that is a token of kind k, {} if none */
    SyntaxElement token_of_kind(TokenKind k) const;
    NodeIndex n = 0;
};

/*
 * A child: a node, whose view this is (every accessor of SyntaxRef), or a
 * token, for which the view is empty and the questions below answer.
 */
class SyntaxElement : public SyntaxRef
{
  public:
    SyntaxElement() = default;
    /* a child of the thread's tree */
    explicit SyntaxElement(SyntaxChild c) : SyntaxRef(c), c(c)
    {
    }
    /* a node as a child */
    SyntaxElement(const SyntaxRef &r) : SyntaxRef(r), c(r.child())
    {
    }
    /* a token as a child, to ask it what an element is asked */
    static SyntaxElement from_token(TokenIndex t)
    {
        return SyntaxElement(SyntaxChild::token(t));
    }
    /* false for no child at all (a token is one) */
    explicit operator bool() const
    {
        return c.bits != 0;
    }
    operator SyntaxChild() const
    {
        return c;
    }
    bool is_token() const
    {
        return c.is_token();
    }
    bool is_node() const
    {
        return c.bits && !c.is_token();
    }
    /* the node (0 for a token: read a token with token()).  With
       -DVCC_CHECK_SYNTAX_VIEWS it is a bug to ask a token for its node
       index, which would silently be 0 where the old child index was the
       token's */
#ifdef VCC_CHECK_SYNTAX_VIEWS
    NodeIndex index(SyntaxPlace at = SyntaxPlace::current()) const
    {
        if (c.is_token())
            common::vbug(at.file_name(), static_cast<int>(at.line()),
                         "SyntaxElement::index() of a token: use token()");
        return SyntaxRef::index();
    }
#else
    NodeIndex index() const
    {
        return SyntaxRef::index();
    }
#endif
    operator NodeIndex() const
    {
        return SyntaxRef::index();
    }
    /* the token (0 for a node) */
    TokenIndex token() const
    {
        if (!c.is_token())
            return 0;
        return TokenIndex{c.index()};
    }
    using SyntaxRef::is;
    /* the items of a list: the children of this node if it is of kind
       list, else this child alone; the commas between them left out:
       for (auto a : x.items(syntax_kind::initializer_list)) */
    SyntaxItems items(SyntaxKind list) const;
    /* the keyword this child is: none for a node or another token */
    StandardKeyword keyword() const
    {
        if (!c.is_token())
            return StandardKeyword::None;
        return syntax_ambient->p.keyword_of(
            syntax_ambient->tokens[TokenIndex{c.index()}]);
    }
    /* the extension keyword this child is ([ext:...]): none for a node or
       another token */
    ExtensionKeyword extension_keyword() const
    {
        if (!c.is_token())
            return ExtensionKeyword::None;
        return syntax_ambient->p.extension_keyword_of(
            syntax_ambient->tokens[TokenIndex{c.index()}]);
    }
    bool is_identifier() const
    {
        return c.is_token() &&
               syntax_ambient->tokens[TokenIndex{c.index()}].kind ==
                   TokenKind::Identifier;
    }
    bool is_literal() const
    {
        return c.is_token() &&
               syntax_ambient->tokens[TokenIndex{c.index()}].kind ==
                   TokenKind::Literal;
    }
    bool is(PreprocessingOpOrPunc op) const
    {
        return is_punctuator(c, op);
    }
    /* the punctuator this child is (Count for a node or another token): for
       a switch over several, the token read once */
    PreprocessingOpOrPunc punctuator() const
    {
        if (!c.is_token())
            return PreprocessingOpOrPunc::Count;
        const Token &t = syntax_ambient->tokens[TokenIndex{c.index()}];
        if (t.kind != TokenKind::OperatorOrPunctuator)
            return PreprocessingOpOrPunc::Count;
        return t.op_or_punc;
    }
    /* whether the child is one of the punctuators */
    template <class... K>
    bool is(PreprocessingOpOrPunc op, PreprocessingOpOrPunc op2,
            K... more) const
    {
        return is(op) || is(op2, more...);
    }
    /* an attribute-specifier, its seq or an alignment-specifier */
    bool is_attribute() const
    {
        return is(SyntaxKind::AttributeSpecifier,
                  SyntaxKind::AttributeSpecifierSeq,
                  SyntaxKind::AlignmentSpecifier);
    }
    bool is(StandardKeyword k) const
    {
        return is_keyword(c, k);
    }
    /* whether the child is one of the keywords */
    template <class... K>
    bool is(StandardKeyword k, StandardKeyword k2, K... more) const
    {
        return is(k) || is(k2, more...);
    }

  private:
    SyntaxChild c = {};
};

/* the children of a node, nodes and tokens, as SyntaxElement */
class SyntaxElements
{
  public:
    class Iterator
    {
      public:
        explicit Iterator(const SyntaxChild *at) : at(at)
        {
        }
        SyntaxElement operator*() const
        {
            return SyntaxElement(*at);
        }
        Iterator &operator++()
        {
            at++;
            return *this;
        }
        bool operator!=(const Iterator &o) const
        {
            return at != o.at;
        }

      private:
        const SyntaxChild *at;
    };
    SyntaxElements() = default;
    SyntaxElements(const SyntaxChild *first, uint32_t count) : run(first, count)
    {
    }
    Iterator begin() const
    {
        return Iterator(run.begin());
    }
    Iterator end() const
    {
        return Iterator(run.end());
    }
    uint32_t size() const
    {
        return run.size();
    }
    SyntaxElement operator[](uint32_t i) const
    {
        return SyntaxElement(run[i]);
    }

  private:
    CheckedSpan<const SyntaxChild> run;
};

/* the children of a list, or the one child that is no list, without the
   commas that separate them (SyntaxElement::items) */
class SyntaxItems
{
  public:
    class Iterator
    {
      public:
        Iterator(const SyntaxChild *at, const SyntaxChild *end)
            : at(at), end(end)
        {
            skip();
        }
        SyntaxElement operator*() const
        {
            return SyntaxElement(*at);
        }
        Iterator &operator++()
        {
            at++;
            skip();
            return *this;
        }
        bool operator!=(const Iterator &o) const
        {
            return at != o.at;
        }

      private:
        void skip()
        {
            while (at != end &&
                   SyntaxElement(*at).is(PreprocessingOpOrPunc::Comma))
                at++;
        }
        const SyntaxChild *at;
        const SyntaxChild *end;
    };
    SyntaxItems() = default;
    SyntaxItems(const SyntaxChild *first, uint32_t count) : run(first, count)
    {
    }
    explicit SyntaxItems(SyntaxChild one) : single(one), one(true)
    {
    }
    Iterator begin() const
    {
        CheckedSpan<const SyntaxChild> c = children();
        return {c.begin(), c.end()};
    }
    Iterator end() const
    {
        CheckedSpan<const SyntaxChild> c = children();
        return {c.end(), c.end()};
    }

  private:
    CheckedSpan<const SyntaxChild> children() const
    {
        if (one)
            return {&single, 1};
        return run;
    }
    CheckedSpan<const SyntaxChild> run;
    SyntaxChild single = {};
    bool one = false;
};

/* a node's children from the first-th on (after its leading attributes):
   [] and size() count from there, as the grammar names the rest */
class SyntaxTail
{
  public:
    SyntaxTail(SyntaxRef node, uint32_t first) : node(node), first(first)
    {
    }
    SyntaxElement operator[](uint32_t i) const
    {
        return node[first + i];
    }
    uint32_t size() const
    {
        if (node.size() < first)
            return 0;
        return node.size() - first;
    }
    SyntaxElements elements() const
    {
        return node.elements(first);
    }

  private:
    SyntaxRef node;
    uint32_t first;
};

inline SyntaxItems SyntaxElement::items(SyntaxKind list) const
{
    if (!c)
        return {};
    if (is(list))
        return {children(), size()};
    return SyntaxItems(c);
}

inline SyntaxElement SyntaxRef::operator[](uint32_t i) const
{
    if (i >= size())
        return {};
    return SyntaxElement(children()[i]);
}

inline SyntaxElement SyntaxRef::back() const
{
    if (!size())
        return {};
    return (*this)[size() - 1];
}

inline SyntaxElement SyntaxRef::token_of_kind(TokenKind k) const
{
    for (uint32_t i = 0; i < size(); i++) {
        SyntaxChild c = children()[i];
        if (c.is_token() &&
            syntax_ambient->tokens[TokenIndex{c.index()}].kind == k)
            return SyntaxElement(c);
    }
    return {};
}

inline SyntaxElements SyntaxRef::elements() const
{
    if (!n)
        return {};
    return {children(), size()};
}

inline SyntaxElements SyntaxRef::elements(uint32_t first) const
{
    if (!n || first >= size())
        return {};
    return {children() + first, size() - first};
}

/* the node children of a node, each as a view of type T (tokens are
   skipped), or one node as the only element: for (auto d : seq.declarations()) */
template <class T> class SyntaxRange
{
  public:
    class Iterator
    {
      public:
        Iterator(const SyntaxChild *at, const SyntaxChild *end)
            : at(at), end(end)
        {
            skip();
        }
        T operator*() const
        {
            return T(at->node());
        }
        Iterator &operator++()
        {
            at++;
            skip();
            return *this;
        }
        bool operator!=(const Iterator &o) const
        {
            return at != o.at;
        }

      private:
        void skip()
        {
            while (at != end && (at->is_token() || !at->index()))
                at++;
        }
        const SyntaxChild *at;
        const SyntaxChild *end;
    };
    SyntaxRange() = default;
    SyntaxRange(const SyntaxChild *first, uint32_t count) : run(first, count)
    {
    }
    /* the one element c */
    explicit SyntaxRange(SyntaxChild c) : single(c), one(true)
    {
    }
    Iterator begin() const
    {
        CheckedSpan<const SyntaxChild> c = children();
        return Iterator(c.begin(), c.end());
    }
    Iterator end() const
    {
        CheckedSpan<const SyntaxChild> c = children();
        return Iterator(c.end(), c.end());
    }

  private:
    CheckedSpan<const SyntaxChild> children() const
    {
        if (one)
            return {&single, 1};
        return run;
    }
    CheckedSpan<const SyntaxChild> run;
    SyntaxChild single = {};
    bool one = false;
};

/* one callable from several lambdas, for visit:
   d.visit(Overloaded{[&](FunctionDefinition f) {...},
                      [&](Declaration other) {...}}) */
// NOLINTNEXTLINE(misc-multiple-inheritance): the overload set of lambdas
template <class... F> struct Overloaded : F... {
    using F::operator()...;
};
template <class... F> Overloaded(F...) -> Overloaded<F...>;

/* f(v), or, when no case takes v's view alone (a case of a sum v is in
   and the visitor's default both convert it), f of the narrowest of the
   sums Sums (v's, narrowest first) a case takes: the most specific case */
template <class S, class... Rest, class F, class V>
decltype(auto) syntax_call_sum(F &f, V v)
{
    if constexpr (requires { f(S(v)); } || sizeof...(Rest) == 0)
        return f(S(v));
    else
        return syntax_call_sum<Rest...>(f, v);
}
template <class... Sums, class F, class V> decltype(auto) syntax_call(F &f, V v)
{
    if constexpr (requires { f(v); } || sizeof...(Sums) == 0)
        return f(v);
    else
        return syntax_call_sum<Sums...>(f, v);
}

/* a member function of self as a callable for visit */
template <class T, class R, class A>
auto bind_member(T *self, R (T::*member)(A))
{
    return [self, member](A a) { return (self->*member)(a); };
}

/*
 * What a view adds to the generated one: SyntaxExtra<View> is its base.
 * A sum's visit calls f with the view of the alternative the node is, or
 * with the sum itself for a node the grammar does not place there
 * ((unparsed), (erroneous)).  Each alternative's view converts to the sum,
 * so a case taking the sum is the visitor's default; a visitor without one
 * needs a case for every alternative, or it does not compile.
 */
/* what every SyntaxExtra<View> has: SyntaxRef's constructors, a view made
   from a node of any kind, and narrow(), which an empty view is made by when
   the node is of another kind (with -DVCC_CHECK_SYNTAX_VIEWS, a bug at the
   caller's line: a view is asked for where a node of its kind is known, and
   x.kind_name() tests) */
class SyntaxExtraBase : public SyntaxRef
{
  public:
    using SyntaxRef::SyntaxRef;
    SyntaxExtraBase() = default;
    SyntaxExtraBase(const SyntaxRef &r) : SyntaxRef(r)
    {
    }

  protected:
    void narrow(bool accepted, [[maybe_unused]] SyntaxPlace at)
    {
        if (accepted)
            return;
#ifdef VCC_CHECK_SYNTAX_VIEWS
        common::vbug(at.file_name(), static_cast<int>(at.line()),
                     "a node converted to a view of another kind");
#endif
        n = 0;
    }
};

template <class View> struct SyntaxExtra : SyntaxExtraBase {
    using SyntaxExtraBase::SyntaxExtraBase;
};

/* [module.import]: a declaration that imports a module unit has the unit's
   translation-unit as its last child ({}: imported before, or not found);
   an implementation unit's module-declaration imports its interface */
struct SyntaxImporting : SyntaxExtraBase {
    using SyntaxExtraBase::SyntaxExtraBase;
    SyntaxElement imported_unit() const
    {
        for (SyntaxElement e : elements())
            if (e.is(SyntaxKind::TranslationUnit))
                return e;
        return {};
    }
};
template <> struct SyntaxExtra<ModuleImportDeclaration> : SyntaxImporting {
    using SyntaxImporting::SyntaxImporting;
};
template <> struct SyntaxExtra<ModuleDeclaration> : SyntaxImporting {
    using SyntaxImporting::SyntaxImporting;
};

/*
 * [namespace.def]/1:
 *
 *     named-namespace-definition:
 *         inline_opt namespace attribute-specifier-seq_opt identifier { namespace-body }
 *
 * its attribute-specifier-seq ({} without one): the node before the
 * identifier (no generated accessor: a namespace-body may be an
 * attribute-declaration, a node of the same kinds)
 */
template <> struct SyntaxExtra<NamedNamespaceDefinition> : SyntaxExtraBase {
    using SyntaxExtraBase::SyntaxExtraBase;
    SyntaxElement attribute_specifier_seq() const
    {
        for (SyntaxElement e : elements()) {
            if (e.is_identifier())
                return {};
            if (!e.is_token())
                return e;
        }
        return {};
    }
};

/*
 * [dcl.fct.def.general]/1:
 *
 *     function-body:
 *         ctor-initializer_opt compound-statement
 *         function-try-block
 *         = default ;
 *         = delete ;
 *
 * with [dcl.fct.def.delete]'s = delete ( string-literal ) ; and, in the
 * first pass over a member-specification, a body kept as its tokens
 * (unparsed).
 */
template <> struct SyntaxExtra<FunctionBody> : SyntaxExtraBase {
    using SyntaxExtraBase::SyntaxExtraBase;
    bool unparsed() const
    {
        return is(SyntaxKind::FunctionBody) && size() == 1 &&
               (*this)[0].is(SyntaxKind::Unparsed);
    }
    bool defaulted() const
    {
        return is(SyntaxKind::FunctionBody) && size() == 3 &&
               (*this)[0].is(PreprocessingOpOrPunc::Equal) &&
               (*this)[1].is(StandardKeyword::Default);
    }
    bool deleted() const
    {
        return is(SyntaxKind::FunctionBody) && size() >= 3 &&
               (*this)[0].is(PreprocessingOpOrPunc::Equal) &&
               (*this)[1].is(StandardKeyword::Delete);
    }
    /* ctor-initializer_opt compound-statement: the compound-statement
       ({} for another form) and the ctor-initializer ({} if none) */
    SyntaxElement compound_statement() const
    {
        if (!is(SyntaxKind::FunctionBody))
            return {};
        auto last = back();
        if (!last.is(SyntaxKind::CompoundStatement) || size() > 2 ||
            (size() == 2 && !(*this)[0].is(SyntaxKind::CtorInitializer)))
            return {};
        return last;
    }
    SyntaxElement ctor_initializer() const
    {
        if (!compound_statement() || size() != 2)
            return {};
        return (*this)[0];
    }
    /* a compound-statement alone: what analysis handles for any function
       (a ctor-initializer is a constructor's) */
    bool plain() const
    {
        return compound_statement() && size() == 1;
    }
    /* [except.pre]/1: function-try-block: try ctor-initializer_opt compound-statement handler-seq: its
       compound-statement ({} for another form), ctor-initializer ({} if none) and handler-seq (one
       handler alone is the node itself) */
    SyntaxElement try_compound_statement() const
    {
        if (!is(SyntaxKind::FunctionTryBlock) || size() < 3 || size() > 4 ||
            !(*this)[size() - 2].is(SyntaxKind::CompoundStatement))
            return {};
        return (*this)[size() - 2];
    }
    SyntaxElement try_ctor_initializer() const
    {
        if (!try_compound_statement() || size() != 4 ||
            !(*this)[1].is(SyntaxKind::CtorInitializer))
            return {};
        return (*this)[1];
    }
    SyntaxElement try_handlers() const
    {
        if (!try_compound_statement() ||
            !back().is(SyntaxKind::HandlerSeq, SyntaxKind::Handler))
            return {};
        return back();
    }
    /* the compound-statement of either form with a ctor-initializer_opt ({} for = default, = delete or
       an unparsed body) */
    SyntaxElement any_compound_statement() const
    {
        if (try_handlers())
            return try_compound_statement();
        return compound_statement();
    }
    SyntaxElement any_ctor_initializer() const
    {
        if (try_handlers())
            return try_ctor_initializer();
        return ctor_initializer();
    }
};

/*
 * [dcl.fct.def.general]/1:
 *
 *     function-definition:
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator
 *             virt-specifier-seq_opt function-body
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator
 *             requires-clause function-body
 *
 * ([ext:gnu_attributes] may come first too.)
 */
template <> struct SyntaxExtra<FunctionDefinition> : SyntaxExtraBase {
    using SyntaxExtraBase::SyntaxExtraBase;
    /* the declarator after the decl-specifier-seq ({} without one; a
       declarator that is only its identifier is that token) */
    SyntaxElement declarator() const
    {
        for (uint32_t i = 0; i + 1 < size(); i++)
            if ((*this)[i].is(SyntaxKind::DeclSpecifierSeq))
                return (*this)[i + 1];
        return {};
    }
    /* decl-specifier-seq declarator function-body and nothing after the
       decl-specifier-seq: no virt-specifier-seq, requires-clause or
       function-try-block (what comes before it is the caller's) */
    bool plain() const
    {
        return size() >= 3 &&
               (*this)[size() - 3].is(SyntaxKind::DeclSpecifierSeq) &&
               (*this)[size() - 1].is(SyntaxKind::FunctionBody);
    }
};

/*
 * One alternative of a production, as vtest --gen syntax-views writes it for an
 * alternative view (a node's children read by the alternative they match,
 * where the kinds alone do not tell positions apart: postfix-expression [
 * expr-or-braced-init-list ] against postfix-expression ( expression-list_opt
 * )).  Each item is a token of the alternative, or a nonterminal: a node of
 * a kind its view accepts, or a token where the parser lets one stand for
 * it (an identifier, a literal, this).
 */
/* SyntaxPatternItem::accepts of an item that no node matches */
inline bool syntax_accepts_nothing(SyntaxKind)
{
    return false;
}

struct SyntaxPatternItem {
    enum class What : uint8_t {
        Punctuator, /* value: preprocessing_op_or_punc */
        Keyword,    /* value: standard_keyword */
        Identifier,
        StringLiteral,
        Nonterminal, /* accepts; token: what token may stand for it */
        /* one operator-or-punctuator token: a nonterminal of only
           punctuators, which makes no node (fold-operator, unary-operator) */
        PunctuatorAny,
        /* one keyword token: an extension keyword (ext/extension-keywords.h),
           whose kind the parser's table has */
        AnyKeyword,
    };
    What what = What::Punctuator;
    bool optional = false;
    /* nonterminal: a token other than a punctuator may stand for it */
    bool token = false;
    uint8_t value = 0;
    /* the slot of the view the item fills, or -1 */
    int8_t slot = -1;
    /* nonterminal: the node kinds that may stand for it (none: no node) */
    bool (&accepts)(SyntaxKind) = syntax_accepts_nothing;
};

/* the operator of a binary expression or assignment of kind `of`, whose token
   is `op`: [temp.names]/3, "the first non-nested >> is treated as two
   consecutive but distinct > tokens, the first of which is taken as the end of
   the template-argument-list": the token is whole, and what is left of it
   behind that > is told by what the parser made of it */
constexpr PreprocessingOpOrPunc syntax_operator(SyntaxKind of,
                                                PreprocessingOpOrPunc whole)
{
    if (of == SyntaxKind::RelationalExpression &&
        whole == PreprocessingOpOrPunc::GreaterGreater)
        return PreprocessingOpOrPunc::Greater;
    return whole;
}

/* (Count: `op`, an operand of a fold-expression perhaps, is no operator) */
inline PreprocessingOpOrPunc syntax_operator(SyntaxKind of, SyntaxElement op)
{
    if (!op.is_token())
        return PreprocessingOpOrPunc::Count;
    const Token &token = syntax_ambient->tokens[op.token()];
    if (token.kind != TokenKind::OperatorOrPunctuator)
        return PreprocessingOpOrPunc::Count;
    return syntax_operator(of,
                           preprocessing_op_or_punc_primary(token.op_or_punc));
}

[[gnu::always_inline]] constexpr bool
syntax_pattern_item_matches(const SyntaxPatternItem &p, SyntaxElement c)
{
    switch (p.what) {
    case SyntaxPatternItem::What::Punctuator:
        /* the > that closes a template-argument-list may be the first of a
           >> ([temp.names]/3) */
        if (static_cast<PreprocessingOpOrPunc>(p.value) ==
                PreprocessingOpOrPunc::Greater &&
            c.is(PreprocessingOpOrPunc::GreaterGreater))
            return true;
        return c.is(static_cast<PreprocessingOpOrPunc>(p.value));
    case SyntaxPatternItem::What::Keyword:
        return c.is(static_cast<StandardKeyword>(p.value));
    case SyntaxPatternItem::What::Identifier:
        return c.is_identifier();
    case SyntaxPatternItem::What::AnyKeyword:
        return c.is_token() &&
               syntax_ambient->tokens[c.token()].kind == TokenKind::Keyword;
    case SyntaxPatternItem::What::PunctuatorAny:
        return c.is_token() && syntax_ambient->tokens[c.token()].kind ==
                                   TokenKind::OperatorOrPunctuator;
    case SyntaxPatternItem::What::StringLiteral:
        return c.is_token() &&
               syntax_ambient->tokens[c.token()].kind == TokenKind::Literal;
    case SyntaxPatternItem::What::Nonterminal:
        if (c.is_token())
            return p.token && syntax_ambient->tokens[c.token()].kind !=
                                  TokenKind::OperatorOrPunctuator;
        return p.accepts(c.kind());
    }
    return false;
}

/* whether children[at..size) match items[i..count), filling slots; an
   optional item is tried present first */
inline bool syntax_pattern_match(const SyntaxChild *children, uint32_t size,
                                 uint32_t at, const SyntaxPatternItem *items,
                                 uint32_t i, uint32_t count,
                                 SyntaxElement *slots)
{
    if (i == count)
        return at == size;
    const SyntaxPatternItem &p = items[i];
    if (at < size) {
        SyntaxElement c(children[at]);
        if (syntax_pattern_item_matches(p, c) &&
            syntax_pattern_match(children, size, at + 1, items, i + 1, count,
                                 slots)) {
            if (p.slot >= 0)
                slots[p.slot] = c;
            return true;
        }
        /* [ext:gnu_attributes]: GCC's attributes where the grammar has none */
        if (c.is(SyntaxKind::GnuAttributeSpecifier) &&
            syntax_pattern_match(children, size, at + 1, items, i, count,
                                 slots))
            return true;
    }
    if (!p.optional)
        return false;
    if (p.slot >= 0)
        slots[p.slot] = {};
    return syntax_pattern_match(children, size, at, items, i + 1, count, slots);
}

/* OPTIMIZATION: the same in one pass, each child taken by the first item that
   it matches: Unknown when an item taken or passed over before might have to
   give way, which syntax_pattern_match finds out.  The items are the
   compiler's to read: what is left of them is a comparison each.  (They are
   template arguments by value: MSVC 14.52 fails, C1001, on one that is a
   reference in a template of an imported module) */
enum class SyntaxPatternPass : uint8_t { Matches, Differs, Unknown };
template <auto Items> struct SyntaxPatternReader {
    const SyntaxChild *children = {};
    uint32_t size = 0;
    SyntaxElement *slots = {};
    uint32_t at = 0;
    bool chosen = false;
    SyntaxPatternPass result = SyntaxPatternPass::Matches;

    /* whether the items go on after the I-th */
    template <size_t I> [[gnu::always_inline]] bool item()
    {
        constexpr SyntaxPatternItem p = Items[I];
        SyntaxElement c;
        if (at < size &&
            syntax_pattern_item_matches(p, SyntaxElement(children[at]))) {
            c = SyntaxElement(children[at++]);
            /* (GCC's attributes, taken here, may be passed over instead) */
            if (p.optional || c.is(SyntaxKind::GnuAttributeSpecifier))
                chosen = true;
        } else if (at < size && SyntaxElement(children[at])
                                    .is(SyntaxKind::GnuAttributeSpecifier)) {
            result = SyntaxPatternPass::Unknown;
            return false;
        } else if constexpr (!p.optional) {
            result = chosen ? SyntaxPatternPass::Unknown
                            : SyntaxPatternPass::Differs;
            return false;
        }
        if constexpr (p.slot >= 0)
            slots[p.slot] = c;
        return true;
    }
    template <size_t... I>
    [[gnu::always_inline]] SyntaxPatternPass read(std::index_sequence<I...>)
    {
        if (!(item<I>() && ...) || at == size)
            return result;
        if (chosen ||
            SyntaxElement(children[at]).is(SyntaxKind::GnuAttributeSpecifier))
            return SyntaxPatternPass::Unknown;
        return SyntaxPatternPass::Differs;
    }
};

/* the item at a child position fixed by the items before it (all required,
   one child each) that tells the alternative soonest, a token; -1: none.
   (constexpr: clang 23 writes an uninitialized word to the module file for a
   consteval call in a template's constexpr variable, and the importers of a
   file that differs in each build are never ccache's hits) */
constexpr int syntax_pattern_anchor(const auto &items)
{
    for (size_t i = 0; i < items.size(); i++) {
        if (items[i].optional)
            return -1;
        if (items[i].what != SyntaxPatternItem::What::Nonterminal)
            return static_cast<int>(i);
    }
    return -1;
}

/* an alternative view's state: the node, if it matched one of the view's
   alternatives, and what each slot holds */
template <uint32_t Slots> struct SyntaxAlternative {
    SyntaxRef node;
    SyntaxElement slots[Slots] = {};
    explicit operator bool() const
    {
        return static_cast<bool>(node);
    }
    /* n as the first of the alternatives that matches */
    template <auto... Alternatives>
    [[gnu::always_inline]] void match(SyntaxRef n)
    {
        if (!n)
            return;
        const SyntaxNode &record = syntax_ambient->nodes[n.index().index()];
        const SyntaxChild *children =
            syntax_ambient->child_lists + record.first_child;
        if ((alternative<Alternatives>(children, record.child_count) || ...))
            node = n;
    }

  private:
    template <auto Items>
    [[gnu::always_inline]] bool alternative(const SyntaxChild *children,
                                            uint32_t size)
    {
        constexpr int anchor = syntax_pattern_anchor(Items);
        if constexpr (anchor >= 0) {
            constexpr SyntaxPatternItem p = Items[anchor];
            if ((anchor >= size || !syntax_pattern_item_matches(
                                       p, SyntaxElement(children[anchor]))) &&
                /* (GCC's attributes before it move it) */
                !attribute_among(children, size))
                return false;
        }
        SyntaxPatternReader<Items> reader{
            .children = children, .size = size, .slots = slots};
        SyntaxPatternPass pass =
            reader.read(std::make_index_sequence<Items.size()>());
        if (pass == SyntaxPatternPass::Matches)
            return true;
        for (SyntaxElement &s : slots)
            s = {};
        return pass == SyntaxPatternPass::Unknown &&
               backtracked(children, size, Items.data(), Items.size());
    }
    static bool attribute_among(const SyntaxChild *children, uint32_t size)
    {
        for (const auto &child : common::vspan(children, size))
            if (SyntaxElement(child).is(SyntaxKind::GnuAttributeSpecifier))
                return true;
        return false;
    }
    [[gnu::cold, gnu::noinline]] bool
    backtracked(const SyntaxChild *children, uint32_t size,
                const SyntaxPatternItem *items, uint32_t count)
    {
        if (syntax_pattern_match(children, size, 0, items, 0, count, slots))
            return true;
        for (SyntaxElement &s : slots)
            s = {};
        return false;
    }
};

/*
 * [temp.names]/1:
 *
 *     simple-template-id:
 *         template-name < template-argument-list_opt >
 *     template-name:
 *         identifier
 */
template <> struct SyntaxExtra<SimpleTemplateId> : SyntaxExtraBase {
    using SyntaxExtraBase::SyntaxExtraBase;
    /* the template-name, an identifier token ({} for another node) */
    SyntaxElement template_name() const
    {
        if (!is(SyntaxKind::SimpleTemplateId) || size() < 3 ||
            !(*this)[0].is_identifier())
            return {};
        return (*this)[0];
    }
    /* the template-argument-list or its one argument, {} for < > */
    SyntaxElement arguments() const
    {
        if (!template_name() || size() != 4)
            return {};
        return (*this)[2];
    }
};

/*
 * [dcl.decl.general]/5, [dcl.name]/1:
 *
 *     noptr-declarator:
 *         declarator-id attribute-specifier-seq_opt
 *         noptr-declarator parameters-and-qualifiers
 *         noptr-declarator [ constant-expression_opt ]
 *             attribute-specifier-seq_opt
 *         ( ptr-declarator )
 *
 * and noptr-abstract-declarator alike: the parser makes one node of a head
 * (the parenthesized declarator, or ..._opt and the declarator-id) and the
 * suffixes after it.
 */
struct NoptrDeclaratorParts : SyntaxRef {
    using SyntaxRef::SyntaxRef;
    /* ( ptr-declarator ): the declarator in the parentheses */
    SyntaxElement parenthesized() const
    {
        uint32_t at = 1 + parenthesized_attributes();
        if (!(*this)[0].is(PreprocessingOpOrPunc::LeftParenthesis) ||
            !(*this)[at + 1].is(PreprocessingOpOrPunc::RightParenthesis))
            return {};
        return (*this)[at];
    }
    /* [ext:gnu_attributes] ( gnu-attribute-specifier-seq ptr-declarator ):
       how many gnu-attribute-specifiers follow the ( */
    uint32_t parenthesized_attributes() const
    {
        uint32_t count = 0;
        if (!(*this)[0].is(PreprocessingOpOrPunc::LeftParenthesis))
            return 0;
        while ((*this)[1 + count].is(SyntaxKind::GnuAttributeSpecifier))
            count++;
        return count;
    }
    /* ... and the k-th of them */
    SyntaxElement parenthesized_attribute(uint32_t k) const
    {
        if (k >= parenthesized_attributes())
            return {};
        return (*this)[1 + k];
    }
    /* the ... of a parameter pack's declarator */
    SyntaxElement ellipsis() const
    {
        if (!(*this)[0].is(PreprocessingOpOrPunc::Ellipsis))
            return {};
        return (*this)[0];
    }
    /* what follows the ..._opt when it is not a suffix or parenthesis:
       the declarator-id (an identifier, a qualified-id, ...) */
    SyntaxElement declarator_id() const
    {
        uint32_t at = 0;
        if (ellipsis())
            at = 1;
        auto id = (*this)[at];
        if (!id || id.is(PreprocessingOpOrPunc::LeftParenthesis) ||
            id.is(PreprocessingOpOrPunc::LeftBracket) ||
            id.is(SyntaxKind::ParametersAndQualifiers))
            return {};
        return id;
    }
};

/*
 * [dcl.meaning]/1: "A declarator contains exactly one declarator-id; it
 * names the entity that is declared."  A declarator taken apart by its
 * syntax alone, without its meaning (which is semantic_analysis::declarator's):
 * the declarator-id, the noptr-declarator it heads and what wraps them.
 *
 * It reads through
 *
 *     init-declarator, member-declarator: the declarator (an initializer,
 *         virt-specifiers, a bit-field width or a requires-clause after
 *         it are not the declarator's)
 *     declarator: noptr-declarator parameters-and-qualifiers
 *         trailing-return-type ([dcl.decl.general]/4), the trailing one
 *     [ext:gnu_asm_labels] declarator gnu-asm-label_opt attributes
 *     ptr-declarator: ptr-operator ptr-declarator ([dcl.ptr], [dcl.ref],
 *         [dcl.mptr])
 *     noptr-declarator: ( ptr-declarator ) suffixes
 *
 * to the noptr-declarator whose head is the declarator-id, or to the
 * declarator-id itself when it stands alone (the parser makes no node for
 * a noptr-declarator that is only its declarator-id).  The abstract forms
 * are read alike, with no declarator-id.
 */
struct DeclaratorParts {
    /* the declarator-id: an identifier token, or a qualified-id,
       unqualified-id (~ class-name), simple-template-id,
       operator-function-id, literal-operator-id or conversion-function-id
       node; {} for an abstract declarator or what is no declarator */
    SyntaxElement id;
    /* the noptr-declarator (or noptr-abstract-declarator) whose head is the
       declarator-id or the ... of a pack, and whose suffixes are the first
       derivations of what is declared ([dcl.meaning]/3); {} when the
       declarator-id stands alone */
    SyntaxRef noptr;
    /* the ... of a parameter pack's declarator ([dcl.fct]/21) */
    SyntaxElement ellipsis;
    /* declarator's trailing-return-type ([dcl.fct]/2), {} without one */
    SyntaxElement trailing_return;
    /* no ptr-operator and no parentheses come between the declarator and
       its declarator-id: what it declares is the declarator-id's own
       noptr-declarator's derivations, then the decl-specifier-seq's type */
    bool direct = true;

    DeclaratorParts() = default;
    explicit DeclaratorParts(SyntaxElement d)
    {
        while (d) {
            if (d.is_token()) {
                if (d.is_identifier())
                    id = d;
                else if (d.is(PreprocessingOpOrPunc::Ellipsis))
                    ellipsis = d;
                return;
            }
            switch (d.kind()) {
            case SyntaxKind::InitDeclarator:
            case SyntaxKind::MemberDeclarator:
            case SyntaxKind::GnuDeclarator:
                d = d[0];
                continue;
            case SyntaxKind::Declarator:
            case SyntaxKind::AbstractDeclarator:
                if (d.back().is(SyntaxKind::TrailingReturnType))
                    trailing_return = d.back();
                d = d[0];
                continue;
            case SyntaxKind::PtrDeclarator:
            case SyntaxKind::PtrAbstractDeclarator:
                /* ptr-operator ptr-declarator_opt */
                direct = false;
                if (d.size() != 2)
                    return;
                d = d[1];
                continue;
            case SyntaxKind::NoptrDeclarator:
            case SyntaxKind::NoptrAbstractDeclarator: {
                SyntaxRef node = d;
                NoptrDeclaratorParts parts(node);
                if (SyntaxElement inner = parts.parenthesized()) {
                    direct = false;
                    d = inner;
                    continue;
                }
                noptr = node;
                ellipsis = parts.ellipsis();
                id = parts.declarator_id();
                return;
            }
            case SyntaxKind::QualifiedId:
            case SyntaxKind::UnqualifiedId:
            case SyntaxKind::SimpleTemplateId:
            case SyntaxKind::OperatorFunctionId:
            case SyntaxKind::LiteralOperatorId:
            case SyntaxKind::ConversionFunctionId:
                id = d;
                return;
            default:
                return;
            }
        }
    }
    /* the first declarator of a simple-declaration, member-declaration or
       function-definition (a template-declaration's or
       explicit-specialization's: its declaration's), taken apart; a
       declarator is taken apart as itself.  The decl-specifier-seq,
       attributes and function-body are not declarators, and a declarator
       that is only its identifier is that token ([dcl.decl.general]/1) */
    static DeclaratorParts of_declaration(SyntaxRef n)
    {
        while (n.is(SyntaxKind::TemplateDeclaration,
                    SyntaxKind::ExplicitSpecialization) &&
               n.back().is_node())
            n = n.back();
        if (!n.is(SyntaxKind::SimpleDeclaration, SyntaxKind::MemberDeclaration,
                  SyntaxKind::FunctionDefinition))
            return DeclaratorParts(n);
        for (SyntaxElement c : n.elements()) {
            if (c.is(SyntaxKind::InitDeclaratorList,
                     SyntaxKind::MemberDeclaratorList))
                return DeclaratorParts(c[0]);
            if (c.is_identifier())
                return DeclaratorParts(c);
            if (!c.is_node() || c.is(SyntaxKind::DeclSpecifierSeq) ||
                c.is_attribute())
                continue;
            DeclaratorParts parts(c);
            if (parts.id)
                return parts;
        }
        return {};
    }
    /* the nested-name-specifier of a qualified declarator-id
       ([dcl.meaning]/2), {} for an unqualified one */
    SyntaxElement qualifier() const
    {
        if (!id.is(SyntaxKind::QualifiedId) ||
            !id[0].is(SyntaxKind::NestedNameSpecifier))
            return {};
        return id[0];
    }
    /* the declarator-id without its nested-name-specifier (and the
       template keyword after it) */
    SyntaxElement unqualified() const
    {
        if (!qualifier())
            return id;
        return id.back();
    }
    /* the parameters-and-qualifiers right after the declarator-id (and its
       attributes): the declarator-id names a function ([dcl.fct]/1),
       whatever ptr-operators around it make of its return type; {} else */
    SyntaxElement parameters() const
    {
        if (!noptr)
            return {};
        uint32_t at = 0;
        if (ellipsis)
            at++;
        if (id)
            at++;
        while (noptr[at].is_attribute())
            at++;
        if (!noptr[at].is(SyntaxKind::ParametersAndQualifiers))
            return {};
        return noptr[at];
    }
};

/*
 * [dcl.init.general]/1:
 *
 *     initializer:
 *         brace-or-equal-initializer
 *         ( expression-list )
 *     brace-or-equal-initializer:
 *         = initializer-clause
 *         braced-init-list
 *
 * and the same ( expression-list_opt ) or braced-init-list after a
 * mem-initializer-id ([class.base.init]/1), after the type of a functional
 * cast ([expr.type.conv]/1) and as a new-initializer ([expr.new]/1).  An
 * initializer taken apart by its form: the parser makes a node of some
 * forms only (a braced-init-list passes through), so the form is read from
 * the children here.
 */
struct InitializerParts {
    enum class SyntaxForm : uint8_t {
        None,
        /* = initializer-clause: copy-initialization ([dcl.init]/15) */
        Equals,
        /* ( expression-list_opt ): direct-initialization (/16) */
        Parenthesized,
        /* braced-init-list: direct-list-initialization ([dcl.init.list]/1) */
        Braced,
    };
    SyntaxForm form = SyntaxForm::None;
    /* equals: the initializer-clause (an expression or a braced-init-list);
       braced: the braced-init-list */
    SyntaxElement clause;
    /* parenthesized: the expression-list, an initializer-list node or its
       one initializer-clause, {} for ( ) */
    SyntaxElement list;

    InitializerParts() = default;
    /* an initializer, brace-or-equal-initializer, braced-init-list or
       new-initializer; none for anything else */
    explicit InitializerParts(SyntaxElement init)
    {
        if (!init.is_node())
            return;
        if (init.is(SyntaxKind::BracedInitList)) {
            form = SyntaxForm::Braced;
            clause = init;
        } else if (init.is(SyntaxKind::BraceOrEqualInitializer)) {
            if (init.size() == 2 && init[0].is(PreprocessingOpOrPunc::Equal)) {
                form = SyntaxForm::Equals;
                clause = init[1];
            }
        } else if (init.is(SyntaxKind::Initializer,
                           SyntaxKind::NewInitializer)) {
            SyntaxRef node = init;
            *this = after(node, 0);
        }
    }
    /* what follows the at-th child of n, to n's end: ( expression-list_opt )
       or a braced-init-list; none for anything else */
    static InitializerParts after(SyntaxRef n, uint32_t at)
    {
        InitializerParts p;
        if (at >= n.size())
            return p;
        uint32_t rest = n.size() - at;
        if (rest == 1 && n[at].is(SyntaxKind::BracedInitList)) {
            p.form = SyntaxForm::Braced;
            p.clause = n[at];
        } else if ((rest == 2 || rest == 3) &&
                   n[at].is(PreprocessingOpOrPunc::LeftParenthesis) &&
                   n.back().is(PreprocessingOpOrPunc::RightParenthesis)) {
            p.form = SyntaxForm::Parenthesized;
            if (rest == 3)
                p.list = n[at + 1];
        }
        return p;
    }
    explicit operator bool() const
    {
        return form != SyntaxForm::None;
    }
    /* [dcl.init]/17.1: list-initialization: a braced-init-list, or
       = braced-init-list; the braced-init-list, else {} */
    SyntaxElement braced_list() const
    {
        if (clause.is(SyntaxKind::BracedInitList))
            return clause;
        return {};
    }
    /* parenthesized: the expression-list has more than one
       initializer-clause (or a pack expansion) */
    bool list_of_several() const
    {
        return list.is(SyntaxKind::InitializerList);
    }
};

/*
 * [stmt.iter]/1:
 *
 *     iteration-statement:
 *         while ( condition ) statement
 *         do statement while ( expression ) ;
 *         for ( init-statement condition_opt ; expression_opt ) statement
 *         for ( init-statement_opt for-range-declaration : for-range-initializer ) statement
 *
 * (the init-statement ends with its own ;).  The grammar names each part
 * but the kinds of the condition and the expression overlap, so the
 * parts are named here by their position in each form.
 */
template <> class SyntaxExtra<IterationStatement> : public SyntaxExtraBase
{
  public:
    using SyntaxExtraBase::SyntaxExtraBase;
    /* the keyword the statement begins with: while, do or for */
    StandardKeyword keyword() const
    {
        return (*this)[0].keyword();
    }
    /* the statement: the do's second child, else the last */
    SyntaxElement body() const
    {
        if (keyword() == StandardKeyword::Do)
            return (*this)[1];
        return back();
    }
    /* while ( condition ) statement */
    SyntaxElement while_condition() const
    {
        return (*this)[2];
    }
    /* do statement while ( expression ) ; */
    SyntaxElement do_expression() const
    {
        return (*this)[4];
    }
    /* for ( init-statement condition_opt ; expression_opt ) statement */
    SyntaxElement for_init_statement() const
    {
        return (*this)[2];
    }
    SyntaxElement for_condition() const
    {
        auto c = (*this)[3];
        if (c.is(PreprocessingOpOrPunc::Semicolon))
            return {};
        return c;
    }
    SyntaxElement for_expression() const
    {
        auto c = (*this)[after_for_condition()];
        if (c.is(PreprocessingOpOrPunc::RightParenthesis))
            return {};
        return c;
    }
    /* whether the children are the for's: the ; after the condition_opt,
       then the expression_opt, the ) and the statement */
    bool for_shaped() const
    {
        uint32_t i = 3;
        if (!(*this)[i].is(PreprocessingOpOrPunc::Semicolon))
            i++;
        if (!(*this)[i].is(PreprocessingOpOrPunc::Semicolon))
            return false;
        i++;
        if (i < size() &&
            !(*this)[i].is(PreprocessingOpOrPunc::RightParenthesis))
            i++;
        return i + 2 == size();
    }

  private:
    /* the index after the ; that ends the condition_opt */
    uint32_t after_for_condition() const
    {
        uint32_t i = 3;
        if (!(*this)[i].is(PreprocessingOpOrPunc::Semicolon))
            i++;
        return i + 1;
    }
};

/*
 * [expr.prim.id.qual]/1:
 *
 *     nested-name-specifier:
 *         ::
 *         type-name ::
 *         namespace-name ::
 *         decltype-specifier ::
 *         nested-name-specifier identifier ::
 *         nested-name-specifier template_opt simple-template-id ::
 *
 * The parser makes one node of a leading :: and each name with the :: after
 * it (the last one's may be missing in a node that is cut short).
 */
template <> struct SyntaxExtra<NestedNameSpecifier> : SyntaxExtraBase {
    using SyntaxExtraBase::SyntaxExtraBase;
    /* a name, whether a template keyword came before it (before a
       simple-template-id), and whether the :: follows it */
    struct Part {
        SyntaxElement name;
        bool has_template{};
        bool scoped{};
    };
    class Parts
    {
      public:
        class Iterator
        {
          public:
            Iterator(SyntaxRef node, uint32_t at) : node(node), at(at)
            {
            }
            Part operator*() const
            {
                uint32_t i = at;
                bool has_template = template_before();
                if (has_template)
                    i++;
                return {.name = node[i],
                        .has_template = has_template,
                        .scoped =
                            node[i + 1].is(PreprocessingOpOrPunc::ColonColon)};
            }
            /* (past this part's template, name and ::) */
            Iterator &operator++()
            {
                if (template_before())
                    at++;
                at += 2;
                return *this;
            }
            /* (compared with end(): whether the names are not all seen) */
            bool operator!=(const Iterator &) const
            {
                return at < node.size();
            }

          private:
            bool template_before() const
            {
                return node[at].is(StandardKeyword::Template) &&
                       node[at + 1].is(SyntaxKind::SimpleTemplateId);
            }
            SyntaxRef node;
            uint32_t at;
        };
        Parts(SyntaxRef node, uint32_t first) : node(node), first(first)
        {
        }
        Iterator begin() const
        {
            return {node, first};
        }
        Iterator end() const
        {
            return {node, node.size()};
        }

      private:
        SyntaxRef node;
        uint32_t first;
    };
    /* begins with the :: of the global namespace */
    bool global() const
    {
        return size() && (*this)[0].is(PreprocessingOpOrPunc::ColonColon);
    }
    /* the names, each with whether its :: follows */
    Parts parts() const
    {
        if (global())
            return {*this, 1};
        return {*this, 0};
    }
};

/*
 * [over.oper.general]/1:
 *
 *     operator-function-id:
 *         operator operator
 *
 * where the operator is a punctuator, new or delete (with [ ] after it for
 * the array forms), or ( ) or [ ] (the second token of a pair is a child).
 */
template <> struct SyntaxExtra<OperatorFunctionId> : SyntaxExtraBase {
    using SyntaxExtraBase::SyntaxExtraBase;
    /* the operator keyword: the name's token */
    SyntaxElement operator_keyword() const
    {
        return (*this)[0];
    }
    /* the operator: a punctuator, new or delete */
    SyntaxElement symbol() const
    {
        return (*this)[1];
    }
    /* new[] and delete[] */
    bool is_array_form() const
    {
        return size() == 4;
    }
};

/*
 * [over.literal]/1:
 *
 *     literal-operator-id:
 *         operator string-literal identifier
 *         operator user-defined-string-literal
 */
template <> struct SyntaxExtra<LiteralOperatorId> : SyntaxExtraBase {
    using SyntaxExtraBase::SyntaxExtraBase;
    SyntaxElement operator_keyword() const
    {
        return (*this)[0];
    }
    /* the string-literal (which has no characters), or the
       user-defined-string-literal that has the suffix after its quotes */
    SyntaxElement literal() const
    {
        return (*this)[1];
    }
    /* the suffix identifier of the first form ({} for the second) */
    SyntaxElement suffix_identifier() const
    {
        if (size() != 3)
            return {};
        return (*this)[2];
    }
};

} // namespace cplusplus

/* the views themselves, which need all of the above */
#include "frontend/cplusplus/syntax-views.h"

#endif
