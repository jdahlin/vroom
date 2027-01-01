/*
 * parse.h: the C++ parser, written against the standard
 * (doc/PLAN-cxx-parse.md).
 *
 * [lex.phases]/1.7: "Each preprocessing token is converted into a token.
 * The resulting tokens are syntactically and semantically analyzed and
 * translated as a translation unit."  This header is the syntactic analysis:
 * the tokens of phase 7 (token_stream), the syntax tree of the grammar's
 * nonterminals (syntax_tree), the kinds of name the grammar depends on
 * (declared_names) and the parser.
 *
 * The storage is flat and indexed so that it can be cached and tuned later
 * without changing the interfaces: a token is a token_index, a node is a
 * node_index, a name is the preprocessor's identifier number.
 */
#ifndef VCC_CPLUSPLUS_PARSE_H
#define VCC_CPLUSPLUS_PARSE_H

#include "frontend/cplusplus/hash-table.h"
#include "frontend/cplusplus/stable-array.h"
#include "frontend/cplusplus/optional.h"
#include "frontend/cplusplus/owned.h"
#include "frontend/cplusplus/table-index.h"
#include "frontend/cplusplus/cplusplus.h"
#include "frontend/cplusplus/flags.h"
#include "frontend/cplusplus/keywords.h"
#include "frontend/cplusplus/module-imports.h"
#include "frontend/cplusplus/syntax-kinds.h"
#include "frontend/builtin-bodies.h"
#include "frontend/lane-builtins.h"
#include "port/cpu.h"
#include "frontend/pp/cxx.h"
#include <initializer_list>
#include <array>
#include <string_view>

namespace cplusplus
{

/* ---- the tokens of phase 7 --------------------------------------------- */

/* a token of the translation unit: its place in the token_stream */
using TokenIndex = TableIndex<struct TokenTag>;

/* a set of operators and punctuators, a bit for each */
using OperatorSet = uint64_t;
constexpr OperatorSet
operator_set(std::initializer_list<PreprocessingOpOrPunc> any)
{
    static_assert(static_cast<unsigned>(PreprocessingOpOrPunc::Count) < 64);
    OperatorSet set = 0;
    for (PreprocessingOpOrPunc op : any)
        set |= OperatorSet{1} << static_cast<unsigned>(op);
    return set;
}

/*
 * [lex.phases]/1.5-1.7 over the preprocessor: escape sequences converted,
 * "Adjacent string literal tokens are concatenated", and "Each preprocessing
 * token is converted into a token".  The tokens are made as they are asked
 * for and kept, so the parser looks ahead and goes back by index.
 */
class TokenStream
{
  public:
    /* the tokens ended but the source goes on (preprocessor::enter_main):
       the end-of-file token is taken back */
    void resume();
    /* at the end of the tokens, `at`: the functions of the builtins they name whose
       behaviour both languages have as text (frontend/builtin-bodies.h),
       declared by the tokens that follow; false: none are missing */
    bool enter_builtins(TokenIndex at);
    /* ... whose tokens were read */
    void leave_builtins();
    bool has_builtins() const
    {
        return builtins_first < builtins_end;
    }
    /* the token is of the last such text */
    bool of_builtins(TokenIndex i) const
    {
        return builtins_first <= i && i < builtins_end;
    }
    explicit TokenStream(Preprocessor &pp);
    TokenStream(const TokenStream &) = delete;
    TokenStream &operator=(const TokenStream &) = delete;
    /* the tokens come from the C preprocessor; before the first one is
       asked for */
    void read_c_preprocessor(pp::Context &p)
    {
        c_source = p;
        pp::embed_runs(&p, true);
        files.use_c_preprocessor(p);
    }

    /* ... a unit's, after share_from a prefix that read one */
    void share_c_preprocessor(pp::Context &p)
    {
        c_source = p;
        pp::embed_runs(&p, true);
        files.share_c_preprocessor(p);
    }

    /* the token at i; every index from the end of the translation unit on is
       the end_of_file token */
    const Token &operator[](TokenIndex i)
    {
        /* OPTIMIZATION: the parser asks about ten times per token, nearly
           always of one that is made: one comparison */
        if (i.index() < tokens.size()) [[likely]]
            return tokens.data()[i.index()];
        return made_through(i);
    }
    /* whether i is at or after the end of the translation unit */
    bool at_end(TokenIndex i)
    {
        make_through(i);
        return (i.index() + 1 >= tokens.size() && complete) ||
               (unit_ends && tokens[i].kind == TokenKind::EndOfFile);
    }
    static constexpr OperatorSet brackets = operator_set(
        {PreprocessingOpOrPunc::LeftParenthesis,
         PreprocessingOpOrPunc::RightParenthesis,
         PreprocessingOpOrPunc::LeftBracket,
         PreprocessingOpOrPunc::RightBracket, PreprocessingOpOrPunc::LeftBrace,
         PreprocessingOpOrPunc::RightBrace});
    /* OPTIMIZATION: the first token from i on that is one of `any` or where
       at_end() is true: what looks ahead over a whole condition or body asks
       nothing of the other tokens */
    TokenIndex next_of(TokenIndex i, OperatorSet any);
    /* [module.import]: the module units whose tokens are among these, each
       after its import's ';' and ended by an end-of-file token of its own,
       where at_end() is true as well */
    ModuleImports modules;
    /* C++20 on: set with modules.configure() */
    bool follows_modules = false;
    /* the preprocessing tokens token i was made of: more than one for
       concatenated string literals ([lex.phases]/1.6) */
    const PreprocessingToken *pieces(TokenIndex i, size_t *count,
                                     bool with_expansion = true);
    /* where the token is: its invocation's place when a macro made it */
    SourceLocation location(TokenIndex i);
    SourcePosition position(TokenIndex i);
    /* the spelling of the token, its pieces separated by one space */
    size_t spelling(TokenIndex i, common::Buffer *out);
    /* ... is `text`: compared where it is kept, of any length */
    bool spells(TokenIndex i, const char *text);
    bool same_spelling(TokenIndex a, TokenIndex b);
    /* what makes the pp-number that token i is no literal; false: token i is
       something else */
    bool diagnose_number(TokenIndex i);
    /* ... of its piece k alone ([lex.phases]/1.6), of pieces()'s count */
    void piece_spelling(TokenIndex i, size_t k, common::Buffer *out);
    /* the number of the token's identifier (the preprocessor's, so equal
       spellings are equal numbers), 0 if it is no identifier */
    uint32_t identifier(TokenIndex i);
    /* the token is the first of a name that is no identifier (operator +,
       [over.oper]/1): identifier() is id for it from now on */
    void name_token(TokenIndex i, uint32_t id);
    /* the ':' at i is a :: from now on (an error that is reported); false:
       another thread reads the tokens too */
    bool read_as_scope(TokenIndex i);
    /* the preprocessing token the token came from (a concatenated string
       literal's first piece, with the concatenation's prefix and kind) */
    PreprocessingToken preprocessing(TokenIndex i);
    /* the token's preprocessing_token::expansion */
    SourceLocation expansion(TokenIndex i);
    /* where the macro invocation that made the token ends, as __LINE__ has it;
       of another token, its place */
    SourceLocation invocation_end(TokenIndex i);
    /* whether the token is spelled in a system header: written there, or in
       a macro defined there (clang issues no -Wold-style-cast for MAP_FAILED);
       answered for a left parenthesis and `register` only, when the C preprocessor reads */
    bool spelled_in_system_header(TokenIndex i);
    /* the token is of a macro's replacement list, not of the text around the
       invocation or of its arguments (in a system header: any macro's) */
    bool in_macro_body(TokenIndex i);

    Preprocessor &pp;
    SourceFiles &files;

    /* source_files::layout_pragma at token i (#pragma pack, ms_struct,
       options align): its regions are found as the tokens are made */
    LayoutPragmas layout_pragma_at(TokenIndex i);
    /* source_files::target_pragma at token i (found as layout_pragma_at) */
    uint32_t target_pragma_at(TokenIndex i);
    /* [ext:gnu_pragmas] the visibility #pragma GCC visibility gives a
       declaration that begins at token i; none in a namespace-definition
       with a visibility attribute of its own that the pragma's region is
       not inside (attributed_namespace) */
    PragmaVisibility visibility_pragma_at(TokenIndex i);
    /* tokens [first, end) are a namespace-definition with a visibility
       attribute */
    void attributed_namespace(TokenIndex first, TokenIndex end);
    /* SourceFiles::symbol_pragmas that ran before token i: their number */
    size_t symbol_pragmas_before(TokenIndex i);
    /* the floating-point rounding mode in effect before token i
       (source_files::floating_point_pragma) */
    SourceFiles::FloatingRoundingMode floating_pragma_at(TokenIndex i);
    /* ... and whether a * b + c may round once (contraction_pragma): a pragma
       in a block is in effect to the block's end */
    SourceFiles::Contraction contraction_at(TokenIndex i);
    /* the tokens made so far */
    size_t made() const
    {
        return tokens.size();
    }
    void freeze(bool protect = false);
    void share_from(const TokenStream &base);
    /* [ext.clang] clang_type_trait_names: the keywords (by their index in
       the keyword table) that are identifiers when no '(' follows them;
       set by the parser before the first token is made */
    OwnedArray<bool> revertible_keywords;

    /* the next token of the C preprocessor, its pragmas acted on, as it
       comes (-fcxx-dump=preprocessed) */
    pp::CxxToken next_preprocessing_token()
    {
        pp::CxxToken t = {};
        read_c(t);
        return t;
    }

  private:
    StableArray<Token, TokenIndex> tokens;
    TokenIndex builtins_first;
    TokenIndex builtins_end;
    std::array<bool,
               frontend::body_bindings.size() + frontend::lane_builtins.size()>
        builtins_given = {};
    /* the left parentheses and `register`s the C preprocessor read from a system header's
       macro, in token order */
    OwnedArray<TokenIndex> system_spelled;
    /* the tokens of macro arguments, where the invocation is not a system
       header's (in_macro_body), in token order */
    OwnedArray<TokenIndex> argument_tokens;
    /* the macro invocation met last */
    struct Invocation {
        uint32_t at = UINT32_MAX;
        bool in_system_header = false;
    };
    Invocation last_invocation;
    bool in_order(const OwnedArray<TokenIndex> &listed, TokenIndex i) const;
    void note_argument(pp::CxxToken &t);
    /* the tokens at which source_files::layout_pragma changed, and what it
       changed to */
    OwnedArray<TokenIndex> layout_change_at;
    OwnedArray<LayoutPragmas> layout_change_to;
    LayoutPragmas layout_pragma_before;
    OwnedArray<TokenIndex> target_change_at;
    OwnedArray<uint32_t> target_change_to;
    uint32_t target_pragma_before = 0;
    OwnedArray<TokenIndex> visibility_change_at;
    OwnedArray<VisibilityPragma> visibility_change_to;
    uint32_t visibility_push_before = 0;
    /* the token each push's region begins at, by its number less one */
    OwnedArray<TokenIndex> visibility_pushed_at;
    struct AttributedNamespace {
        TokenIndex first = 0, end = 0;
    };
    OwnedArray<AttributedNamespace> attributed_namespaces;
    /* the token each of the files' symbol pragmas ran before */
    OwnedArray<TokenIndex> symbol_pragma_at;
    /* the tokens where the state changes, on and off by turns */
    OwnedArray<TokenIndex> floating_change_at;
    OwnedArray<SourceFiles::FloatingRoundingMode> floating_change_to;
    SourceFiles::FloatingRoundingMode floating_pragma_before =
        SourceFiles::FloatingRoundingMode::Default;
    struct ContractionChange {
        TokenIndex at = 0;
        SourceFiles::Contraction to = SourceFiles::Contraction::Default;
        /* the tokens read to find the end of its block, the braces open
           there, and whether the end was among them */
        TokenIndex read = 0;
        uint32_t open = 0;
        bool ended = false;
    };
    OwnedArray<ContractionChange> contraction_changes;
    uint32_t contraction_pragmas_before = 0;
    /* A token is made from one preprocessing token, its own `preprocessing`,
       except a string literal concatenated from several ([lex.phases]/1.6)
       or one the conversion changed: those have their preprocessing tokens
       kept, preprocessing_tokens[first .. first + count), in token order */
    struct KeptPieces {
        TokenIndex at = 0;
        uint32_t first = 0, count = 0;
    };
    OwnedArray<KeptPieces> kept;
    /* token i's entry, empty if it has none */
    CheckedSpan<const KeptPieces> kept_of(TokenIndex i) const;
    CheckedSpan<const char> kept_spelling(TokenIndex i);
    OwnedArray<PreprocessingToken> preprocessing_tokens;
    /* the names name_token gave, rare (an identifier's own number is its
       preprocessing token's, set when first asked) */
    struct NamedToken {
        TokenIndex at = 0;
        uint32_t name = 0;
    };
    OwnedArray<NamedToken> named;
    uint32_t frozen_tokens = 0;
    uint32_t frozen_named = 0;
    /* OPTIMIZATION: preprocessing_token::expansion by runs of tokens, from
       each run's first token on (tokens of one macro invocation share it) */
    struct ExpansionRun {
        TokenIndex first = 0;
        SourceLocation expansion = 0;
        SourceLocation end = 0;
    };
    Optional<const ExpansionRun &> expansion_run(TokenIndex i);
    OwnedArray<ExpansionRun> expansion_runs;
    SourceLocation last_expansion = 0;
    /* the preprocessing token rebuilt from a token: pieces()'s answer for
       one whose own was not kept (a few, so that two answers can be held) */
    std::array<PreprocessingToken, 4> rebuilt;
    uint32_t next_rebuilt = 0;
    PreprocessingToken rebuild(TokenIndex i, bool with_expansion = true);
    /* the run expansion() found last: lookups go mostly in token order */
    size_t last_run = 0;
    bool complete = false;
    /* the end-of-file tokens of imported units made so far */
    uint32_t unit_ends = 0;
    /* the tokens up to i exist: almost always, so tested here */
    void make_through(TokenIndex i)
    {
        if (!complete && tokens.size() <= i.index())
            make_more(i);
    }
    void make_more(TokenIndex i);
    /* token i, made if it was not; past the end, the last */
    const Token &made_through(TokenIndex i);
    [[gnu::noinline]] void make_more_c(TokenIndex i);
    bool is_revertible(int keyword) const
    {
        return keyword >= 0 &&
               static_cast<size_t>(keyword) < revertible_keywords.size() &&
               revertible_keywords[static_cast<size_t>(keyword)];
    }
    /* the last token made is at its macro's invocation (expansion()) */
    void note_expansion(SourceLocation expansion, SourceLocation end)
    {
        if (expansion == last_expansion)
            return;
        expansion_runs.append({.first = TokenIndex{(tokens.size() - 1)},
                               .expansion = expansion,
                               .end = end});
        last_expansion = expansion;
    }
    void note_pragma_changes();
    /* a pragma ran since note_pragma_changes (or this is the first token, for
       what the command line set) */
    bool pragma_ran = true;
    void read_c(pp::CxxToken &t);
    void add_embedded(const pp::CxxToken &run);
    bool is_clause_of_braces(const pp::CxxToken &next) const;
    bool add_file_token();
    void add_c_spelling(const pp::CxxToken *pieces, size_t count);
    Optional<pp::Context &> c_source;
    /* the spellings, a space between a token's pieces: token i's ends at
       c_token_end[i].  Of a token of several pieces (kept), each piece's end,
       in step with preprocessing_tokens */
    OwnedArray<char> c_spellings;
    OwnedArray<uint32_t> c_piece_end;
    OwnedArray<uint32_t> c_token_end;
    /* make_more_c's: the pieces of the token it makes, its room kept from
       one to the next */
    OwnedArray<pp::CxxToken> c_pieces;
    pp::CxxToken c_ahead = {};
    bool c_has_ahead = false;
    /* #embed's bytes that are read as tokens (pp::embed_token), and the next
       of those */
    OwnedArray<uint8_t> embedded_bytes;
    uint64_t next_embedded = 0;
    uint32_t embedded_at = 0;
};

/* ---- the syntax tree ---------------------------------------------------- */

/* SyntaxKind: syntax-kinds.h */

/* the nonterminal as the standard spells it, and the subclause that defines
   it ("" for the scaffolding kinds) */
const char *syntax_kind_name(SyntaxKind kind);
const char *syntax_kind_subclause(SyntaxKind kind);
/* whether the nonterminal is an expression's ([expr.prim] to [expr.comma]):
   a node that has a value, which parentheses around it do not change */
bool syntax_kind_is_expression(SyntaxKind kind);

namespace ast
{
/*
 * A node of the translation unit's syntax tree: its index in the tree's
 * node array; 0 is no node.  A strong type: it does not convert to or from
 * an integer without saying so (node(i), n.index()), so a node and a token
 * (token_index) cannot be mixed up; 0 (the literal) is no node.
 */
struct Node {
    uint32_t i = 0;
    constexpr Node() = default;
    constexpr Node(int zero)
    {
        if (zero != 0)
            literal_zero_required();
    }
    explicit constexpr Node(uint32_t i) : i(i)
    {
    }
    explicit constexpr operator bool() const
    {
        return i != 0;
    }
    constexpr uint32_t index() const
    {
        return i;
    }
    friend constexpr bool operator==(Node a, Node b)
    {
        return a.i == b.i;
    }
    friend constexpr bool operator!=(Node a, Node b)
    {
        return a.i != b.i;
    }
    friend constexpr bool operator<(Node a, Node b)
    {
        return a.i < b.i;
    }
    friend constexpr bool operator>(Node a, Node b)
    {
        return a.i > b.i;
    }
    friend constexpr bool operator<=(Node a, Node b)
    {
        return a.i <= b.i;
    }
    friend constexpr bool operator>=(Node a, Node b)
    {
        return a.i >= b.i;
    }
};
} // namespace ast

/* a node of the translation unit's syntax tree; 0 is no node */
using NodeIndex = ast::Node;

/* a child of a node: a node or a token of the alternative that matched */
struct SyntaxChild {
    uint32_t bits = 0;
    static SyntaxChild node(NodeIndex n)
    {
        return {n.index() << 1};
    }
    static SyntaxChild token(TokenIndex t)
    {
        return {t.index() << 1 | 1};
    }
    bool is_token() const
    {
        return bits & 1;
    }
    uint32_t index() const
    {
        return bits >> 1;
    }
    /* the node (the child is one: a token's index is no node's) */
    NodeIndex node() const
    {
        return NodeIndex(bits >> 1);
    }
    /* false for no child at all (a token is one) */
    explicit operator bool() const
    {
        return bits != 0;
    }
};

/*
 * What the parser found out about a node while it parsed it, which the
 * node's children tell only to who searches them again.  Set where the
 * parser decides, read by analysis (SyntaxRef::has).
 */
enum class SyntaxFact : uint16_t {
    /* parameters-and-qualifiers, and the function-definition,
       simple-declaration or member-declaration whose declarator declares a
       function with them: a parameter's type has a placeholder
       ([dcl.fct]/18: an abbreviated function template) */
    PlaceholderParameter = 1,
    /* simple-declaration, for-range-declaration: with an identifier-list
       ([dcl.pre]/8) */
    StructuredBinding = 2,
    /* noptr-declarator: a function's without a type-specifier, whose
       declarator-id is an identifier that names its class's constructors
       ([class.ctor]/1, [class.qual]/2) */
    Constructor = 4,
    /* nested-name-specifier: its first name is one the global namespace
       itself declares, a namespace's or an alias of one (std::), and no
       scope around the specifier declares another */
    GlobalNamespace = 8,
    /* postfix-expression ( expression-list_opt ): the postfix-expression
       is an identifier that names no type, so this is a call
       ([expr.call]), no conversion ([expr.type.conv]) */
    Call = 16,
    /* Of these, one that is no more than:
       - decl-specifier-seq, defining-type-specifier-seq, type-specifier-seq:
         a type, the standard's simple-type-specifier keywords or an identifier
         that names one, and const and volatile at most once each;
       - ptr-operator: `*`;
       - ptr-declarator, ptr-abstract-declarator: such a ptr-operator, and an
         identifier, another such declarator or nothing;
       - parameter-declaration: such a decl-specifier-seq, and an identifier,
         such a declarator or nothing. */
    Plain = 32,
};
template <> inline constexpr bool is_flag_enum<SyntaxFact> = true;
using SyntaxFacts = Flags<SyntaxFact>;

struct SyntaxNode {
    SyntaxKind kind;
    SyntaxFacts facts;
    /* the node's children are children[first_child .. first_child+child_count) */
    uint32_t first_child, child_count;
    /* the tokens the node covers: [first_token, end_token) */
    TokenIndex first_token, end_token;
};

/*
 * The syntax tree of one translation unit: the nonterminals that matched,
 * each with the nonterminals and tokens of its alternative in order.  Nodes
 * and child lists are two arrays the tree owns; a node is built after its
 * children, so a child's index is smaller than its parent's.
 */
class SyntaxTree
{
  public:
    SyntaxTree();
    SyntaxTree(const SyntaxTree &) = delete;
    SyntaxTree &operator=(const SyntaxTree &) = delete;

    NodeIndex make(SyntaxKind kind, CheckedSpan<const SyntaxChild> children,
                   TokenIndex first_token, TokenIndex end_token,
                   SyntaxFacts facts = {});
    const SyntaxNode &operator[](NodeIndex n) const
    {
        return nodes[n.index()];
    }
    const SyntaxChild *children(NodeIndex n) const
    {
        return child_lists.data() + nodes[n.index()].first_child;
    }
    /* the two arrays: for a reader that holds them (syntax.h) */
    const SyntaxNode *node_data() const
    {
        return nodes.data();
    }
    const SyntaxChild *child_data() const
    {
        return child_lists.data();
    }
    /* the number of nodes, the unused node 0 included */
    uint32_t size() const
    {
        return nodes.size();
    }
    /* how many nodes of a kind the tree has */
    size_t count(SyntaxKind kind) const
    {
        return kind_counts[kind];
    }
    /* its Unparsed nodes, in their order, among some that are none any
       more */
    CheckedSpan<const NodeIndex> unparsed() const
    {
        return {unparsed_nodes.data(), unparsed_nodes.size()};
    }
    /* a tentative parse that failed takes back what it built: the tree as
       it was with node_count nodes */
    void truncate(size_t node_count);
    /* the child list that holds the Unparsed node `at`, made after it,
       holds `with` instead (class_body_once) */
    void replace_unparsed(NodeIndex at, SyntaxChild with);

    /* [temp.names]/3: the '>>' (or '>=', '>>=') tokens whose first '>'
       ended a template-argument-list: such a token is the child of two
       nodes, the first '>' and the rest */
    OwnedArray<TokenIndex> split_tokens;
    bool is_split(TokenIndex t) const;
    /* the template-names used as a type without a template-argument-list:
       a placeholder for a deduced class type ([dcl.type.class.deduct]) or,
       in its class, the injected-class-name ([temp.local]/1) */
    OwnedArray<TokenIndex> template_names_as_types;

    /* the tree under n as indented lines: a nonterminal and where it
       starts, then its children; a token as its spelling in quotes */
    void dump(NodeIndex n, TokenStream &tokens, common::Buffer *out) const;
    /* [basic.link]: the declarations of the translation unit in order:
       those of its declaration-seq, or of a module unit's global module
       fragment, purview and private module fragment (and its
       module-declaration) */
    void declarations(OwnedArray<NodeIndex> *out) const;

    NodeIndex root = 0;
    void share_from(const SyntaxTree &base)
    {
        nodes.clone_from(base.nodes);
        child_lists.clone_from(base.child_lists);
        split_tokens.clone_from(base.split_tokens);
        template_names_as_types.clone_from(base.template_names_as_types);
        unparsed_nodes.clone_from(base.unparsed_nodes);
        kind_counts = base.kind_counts;
        root = base.root;
    }

  private:
    friend class SyntaxRelease;
    void retire_unparsed(NodeIndex at);
    OwnedArray<SyntaxNode> nodes;
    OwnedArray<SyntaxChild> child_lists;
    OwnedArray<NodeIndex> unparsed_nodes;
    EnumArray<SyntaxKind, size_t> kind_counts{};
};

/* ---- syntax given back behind its reader -------------------------------- */

/*
 * The syntax a reader is past, given back to the host while the reader goes
 * on: the pages of the tree's nodes and child lists up to the declaration
 * it has analysed.  What it reads again later (a template's static_assert,
 * the declarator a function's name is spelled from) it keeps first, as a
 * copy after the tree's own nodes; the copy's index is what it stores.
 * Tokens and their spellings stay.  With no room left for a copy, nothing
 * more is given back.  VCC_SYNTAX_RELEASE_CHECK=1 makes what is given back
 * unreadable, and fills what is less than a page with 0xa5, so that a read
 * that breaks the rule is a fault at the reader, or garbage, and not a
 * silent zero.
 */
class SyntaxRelease
{
  public:
    /* `kept`: the tree's first nodes and child lists, which stay: what a
       reader read before this, of a tree that grew since, it reads again
       without a copy */
    struct Kept {
        size_t nodes = 0, child_lists = 0;
    };
    /* all that `tree` has now */
    static Kept so_far(const SyntaxTree &tree);
    explicit SyntaxRelease(SyntaxTree &tree);
    SyntaxRelease(SyntaxTree &tree, Kept kept);
    ~SyntaxRelease();
    SyntaxRelease(const SyntaxRelease &) = delete;
    SyntaxRelease &operator=(const SyntaxRelease &) = delete;
    /* a copy of the tree under n, which stays; `declaration`: all but its
       body, which is a node without children there */
    NodeIndex keep(NodeIndex n, bool declaration = false);
    /* the reader is past the declaration `last`: of it and of what is
       before it, only the copies are read again */
    void release_through(NodeIndex last);
    /* as VCC_SYNTAX_RELEASE_CHECK=1 */
    void check_reads()
    {
        check = true;
    }

  private:
    /* one array's bytes: [first_page, pages) are given back, whole pages;
       a check has filled up to `filled` */
    struct Released {
        size_t first_page = 0, pages = 0, filled = 0;
    };
    /* where the next copy goes, and where the room for copies ends */
    struct Room {
        SyntaxNode *nodes = {};
        SyntaxChild *children = {};
    };
    NodeIndex copy(NodeIndex n, bool declaration);
    NodeIndex append(const SyntaxNode &made);
    bool moved() const;
    void release(void *base, Released &of, size_t end);
    static void restore(void *base, const Released &of);
    void start(const void *base, Released &of, size_t kept_bytes);
    SyntaxTree &tree;
    /* the host's page */
    size_t page_bytes = 0;
    Released nodes, child_lists;
    Room free, limit;
    /* the arrays, which have not moved since */
    const SyntaxNode *nodes_at = {};
    const SyntaxChild *child_lists_at = {};
    /* no room, or an array moved: nothing more is copied or given back */
    bool full = false;
    bool check = false;
};

/* ---- the names the grammar depends on ----------------------------------- */

/*
 * What the grammar asks of a name: [dcl.type.simple] type-name,
 * [temp.names] template-name, [namespace.def] namespace-name, or none of
 * them.  [basic.lookup]/1: "The name lookup rules apply uniformly to all
 * names (including typedef-names, namespace-names, and class-names) wherever
 * the grammar allows such names in the context discussed by a particular
 * rule."
 */
enum class NameKind : uint8_t {
    NotDeclared,
    TypeName,
    /* a class template, an alias template or a template template
       parameter: its template-id names a type ([temp.names]/1) */
    TemplateName,
    NamespaceName,
    /* a variable, enumerator, ...: declared, and none of the above */
    Other,
    /* a function ([temp.names]/2 tells it from other) */
    Function,
    /* a function template, a variable template ([temp.names]/2: "an
       overload set that contains a function template"), a concept
       ([temp.concept]/2) */
    FunctionTemplate,
    VariableTemplate,
    ConceptName,
};

/* whether a name of kind k is a template-name ([temp.names]/2: "name
   lookup finds a template-name or an overload set that contains a
   function template") */
inline bool is_template_kind(NameKind k)
{
    return k == NameKind::TemplateName || k == NameKind::FunctionTemplate ||
           k == NameKind::VariableTemplate || k == NameKind::ConceptName;
}

/* [basic.scope]: the declarative regions the syntax makes */
enum class ScopeKind : uint8_t {
    Namespace,
    Block,
    Class,
    /* [basic.scope.enum]: an enumeration's enumerators, found by E::name
       ([basic.lookup.qual]/1) */
    Enumeration,
    FunctionPrototype,
    TemplateParameter,
};

/* a declarative region of declared_names.  Record 0 is the global
   namespace, and also what a condition reads as no region */
using ScopeIndex = TableIndex<struct ScopeTag>;
/* an optional<scope_index> is none at UINT32_MAX: record 0, the global
   namespace, is a region there */
template <> struct IndexNone<ScopeTag> {
    static constexpr uint32_t value = UINT32_MAX;
};

/*
 * The declarations of a translation unit as far as the grammar needs them:
 * which names are declared in which declarative region, and as what kind.
 * No types, no overload sets: this stands in for [basic.lookup] until the
 * semantic analysis has it in full (doc/PLAN-cxx-parse.md).
 *
 * Every lookup is recorded with its answer, so that a cached parse of the
 * same tokens can later be checked against the names it depended on.
 */
class DeclaredNames
{
  public:
    static constexpr ScopeIndex global_namespace{};

    DeclaredNames();
    DeclaredNames(const DeclaredNames &) = delete;
    DeclaredNames &operator=(const DeclaredNames &) = delete;
    /* everything declared is forgotten and its memory freed, as when it
       was made: when the translation unit is parsed (the analysis has its
       own lookup) */
    void release();
    void share_from(const DeclaredNames &base)
    {
        scopes.copy_on_access(base.scopes, [](Scope &dst, const Scope &src) {
            /* (its ByName is made again when asked for) */
            dst.by_name = 0;
            dst.kind = src.kind;
            dst.enclosing = src.enclosing;
            dst.beyond_local = src.beyond_local;
            dst.names_present = src.names_present;
            dst.declarations.clone_from(src.declarations);
            dst.searched_with.clone_from(src.searched_with);
            dst.complete = src.complete;
            dst.unnamed = src.unnamed;
            dst.specializations.clone_from(src.specializations);
            dst.inline_namespace = src.inline_namespace;
            dst.dependent_base = src.dependent_base;
            dst.unknown_base = src.unknown_base;
        });
        name_states.clone_from(base.name_states);
        epoch++;
        current_scope = base.current_scope;
        read_module = base.read_module;
        dependent_found = base.dependent_found;
        member_template_names.clone_from(base.member_template_names);
        template_parameters_in_effect.clone_from(
            base.template_parameters_in_effect);
        complete_contexts = base.complete_contexts;
        record_lookups = base.record_lookups;
        dependent_bases_last = base.dependent_bases_last;
        lookups.clone_from(base.lookups);
        journal.clone_from(base.journal);
        missed.clone_from(base.missed);
        missed_lookup = base.missed_lookup;
        ignoring_non_types = base.ignoring_non_types;
        ignoring_non_scopes = base.ignoring_non_scopes;
        namespaces_only = base.namespaces_only;
    }

    /* [basic.scope.namespace]/1: a namespace-definition's region; a
       namespace already declared in the current scope is entered again
       ([namespace.def]/2: an original-namespace-name extends it).  The
       members of an inline namespace ([namespace.def]/7) and of an unnamed
       one ([namespace.unnamed]/1) are found by lookup in the enclosing
       namespace too. */
    ScopeIndex enter_namespace(uint32_t name, bool inline_);
    ScopeIndex namespace_declared(ScopeIndex in, uint32_t name) const;
    /* a new region of another kind inside the current one */
    ScopeIndex enter(ScopeKind kind);
    /* a region made by enter() is the current one again: a function
       declarator's parameters, whose scope goes on after the ')' */
    void reenter(ScopeIndex region);
    void leave();
    ScopeIndex current() const
    {
        return current_scope;
    }
    bool is_class(ScopeIndex region) const
    {
        return scopes[region].kind == ScopeKind::Class;
    }

    /* whether the declaring scope has a declaration of name of its own
       (not one a using-directive nominates) */
    bool declares_itself(uint32_t name) const
    {
        return latest_named(scopes[declaring_scope()], name) != 0;
    }
    /* the same of the global namespace */
    bool global_itself_declares(uint32_t name) const
    {
        return latest_named(scopes[global_namespace], name) != 0;
    }
    /* [basic.scope.declarative]/1: the name is introduced into the current
       declarative region; a class-name with the region of its
       member-specification ([class.pre]/1), when it has one */
    void declare(uint32_t name, NameKind kind, ScopeIndex region = 0,
                 bool dependent = false);
    /* ... into another region: an elaborated-type-specifier's
       ([basic.scope.pdecl]/7), a class defined by a qualified name */
    void declare_in(ScopeIndex in, uint32_t name, NameKind kind,
                    ScopeIndex region = 0, bool dependent = false);
    /* [basic.scope.temparam]/1: a template parameter, in the
       template-parameter scope that is current; dependent: it is a type or
       template whose members are not known until it is substituted
       ([temp.dep.type]/7) */
    void declare_template_parameter(uint32_t name, NameKind kind);
    /* the scope a declaration that is not a template parameter belongs
       to: [temp.pre]/2 "The declaration in a template-declaration (if
       any) shall ... declare or define a function, a class, or a
       variable", whose name is in the scope that encloses the
       template-head's */
    ScopeIndex declaring_scope() const;
    bool in_template() const;
    /* whether the declaring scope itself (not an enclosing one) has a
       declaration of the name */
    /* whether name is the class's own in its region (its first declaration
       of itself), not a member typedef-name of the class */
    bool injected_class_name(ScopeIndex region, uint32_t name) const
    {
        for (const Declaration &d : scopes[region].declarations)
            if (d.scope == region)
                return d.name == name;
        return false;
    }
    bool declares_here(uint32_t name) const
    {
        bool concrete = false;
        return find(declaring_scope(), name, 0, concrete).has_value();
    }
    /* [basic.lookup.classref]/1, [temp.names]/4: whether some class
       declares a member template of the name (a function template, a
       class or alias template, a variable template) as the parser has
       read it.  The parser does not know the type of an object
       expression, so this is what it can tell of E.name < : a name no
       class declares as a template is not one, whatever the class of E is.
       Never taken back by rollback(): a tentative parse and the first pass
       of a member-specification both declared it, which is the safe side
       (more names are possible templates). */
    bool declared_as_member_template(uint32_t name) const;
    bool declared_as_member_variable_template(uint32_t name) const;
    /* whether the member templates read of the name are all class or alias
       templates: a template-id of it is then a type */
    bool declared_only_as_member_type_template(uint32_t name) const;
    /* a declaration kept as its tokens may declare a member template of the
       name: the names in it count as declared */
    void assume_member_template(uint32_t name, bool variable = false);
    /* how many lookups have found a dependent name ([temp.dep]): a
       caller that compares it before and after a construct knows whether
       the construct names one */
    uint64_t dependent_found = 0;
    /* whether a region encloses the current one (the current instantiation
       of a class template is named inside it, [temp.dep.type]/1) */
    bool encloses_current(ScopeIndex region) const;
    /* whether a template around region is around the current one too: the
       parameters its members depend on are then in scope here */
    bool shares_template(ScopeIndex region) const;
    /* the template-parameter scopes of an out-of-class member definition
       ([temp.mem]/1, [temp.local]/8): searched after the member's class
       when the declarator-id put the names in its region */
    OwnedArray<ScopeIndex> template_parameters_in_effect;
    /* the parameters of a template's head, in effect while it is read */
    void push_template_parameters(ScopeIndex region)
    {
        template_parameters_in_effect.append(region);
        epoch++;
    }
    void pop_template_parameters()
    {
        template_parameters_in_effect.resize(
            template_parameters_in_effect.size() - 1);
        epoch++;
    }
    /* [basic.scope.pdecl]/7: "the smallest namespace or block scope that
       contains the declaration" */
    ScopeIndex nearest_namespace_or_block() const;
    /* [temp.param]: which parameter name is of the template-heads around
       region: the head, counted from the outermost, and its position there */
    struct ParameterPosition {
        uint32_t head = 0, index = 0;
    };
    Optional<ParameterPosition> template_parameter(ScopeIndex region,
                                                   uint32_t name) const;
    ScopeIndex enclosing_region(ScopeIndex region) const
    {
        return scopes[region].enclosing;
    }
    /* [temp.pre]/1: the current region is inside a template-declaration's
       (a template-parameter scope encloses it) */
    bool within_template() const;
    /* the current region is in a class whose template-head encloses it
       with no template-head of its own between: a member that is not a
       template, of a class template */
    bool within_class_template_member() const;
    ScopeKind kind_of(ScopeIndex region) const
    {
        return scopes[region].kind;
    }
    /* a lambda's region, found to be a template's */
    void make_template(ScopeIndex region)
    {
        scopes[region].kind = ScopeKind::TemplateParameter;
        epoch++;
    }
    /* [class.derived]/2, [class.member.lookup]: the members of a base class
       are found by lookup in the derived class's region, after its own */
    void add_base(ScopeIndex derived, ScopeIndex base, bool concrete = false,
                  bool dependent = false);
    /* a class template that derives from a dependent base the parser does
       not know (its parameter, template <class B> struct M : B): a
       specialization's members may be its arguments' */
    void set_dependent_base(ScopeIndex region)
    {
        scopes[region].dependent_base = true;
    }
    bool has_dependent_base(ScopeIndex region) const
    {
        return scopes[region].dependent_base;
    }
    /* ... or from a dependent base it does know the template of
       (template <class T> struct G : A<T>): the members of A<T> for a T may
       be an explicit or partial specialization's), or from a class with a
       base the parser cannot look into */
    bool derives_from_dependent(ScopeIndex region, unsigned depth = 0) const
    {
        for (const Scope::Searched &other : scopes[region].searched_with) {
            if (scopes[other.region].kind != ScopeKind::Class)
                continue;
            if (other.dependent || has_unresolved_base(other.region))
                return true;
            if (depth < 16 && derives_from_dependent(other.region, depth + 1))
                return true;
        }
        return false;
    }
    /* a member the parser does not find in region may be one of a base */
    bool may_have_unknown_members(ScopeIndex region) const
    {
        return has_unresolved_base(region) || derives_from_dependent(region);
    }
    void set_unknown_base(ScopeIndex region)
    {
        scopes[region].unknown_base = true;
    }
    /* region is that of a specialization of the class template whose region
       is primary */
    void add_specialization(ScopeIndex primary, ScopeIndex region)
    {
        scopes[primary].specializations.append(region);
        epoch++;
    }
    /* whether region has a base that is, or derives from, a class template's
       dependent base: the specialization's own arguments may name where its
       members are (add_argument_bases) */
    bool has_unresolved_base(ScopeIndex region) const
    {
        return scopes[region].dependent_base || scopes[region].unknown_base;
    }
    /* whether the current scope is in a class (a member function's, also
       one defined outside it) with a base the parser cannot look into */
    bool in_class_with_unresolved_base() const
    {
        for (ScopeIndex s = current_scope; s; s = scopes[s].enclosing) {
            if (scopes[s].kind == ScopeKind::Class &&
                (scopes[s].dependent_base || scopes[s].unknown_base))
                return true;
            if (scopes[s].enclosing == s)
                break;
        }
        return false;
    }
    /* [class.mem]/6: "A complete-class context of a class is a function
       body, default argument, noexcept-specifier, or default member
       initializer within the member-specification of the class", where
       "the class is regarded as complete": complete is a region with every
       member the member-specification declares, searched after the
       class's own region in such a context (complete_contexts > 0) */
    ScopeIndex snapshot(ScopeIndex region);
    void set_complete(ScopeIndex region, ScopeIndex complete);
    unsigned complete_contexts = 0;
    /* [basic.lookup.unqual]/10: in the declarator of a friend that is a
       member of another class, the region of that class, `after` which the
       region of the class granting friendship is searched */
    struct Befriended {
        ScopeIndex member_of;
        ScopeIndex after;
    };
    Befriended befriended;
    /* [class.pre]/2: a class-specifier defines a class an earlier
       declaration in the scope `in` may have declared (class X; ...
       class X { ... };): that declaration's region, which a typedef-name
       or alias made in between holds, finds the members of the
       definition's region too; an enum-specifier, an enumeration an
       opaque-enum-declaration declared */
    void define_type(ScopeIndex in, uint32_t name, ScopeIndex region);
    /* [namespace.alias]/2: the identifier is a synonym of the namespace */
    void declare_namespace_alias(uint32_t name, ScopeIndex nominated);
    /* [namespace.udir]/2: "the names in the nominated namespace can be
       used in the scope in which the using-directive appears" */
    void use_namespace(ScopeIndex nominated);
    /* [basic.lookup.unqual]/1: "the scopes are searched for a declaration in
       the order listed ...; name lookup ends as soon as a declaration is
       found for the name"; *scope is the region of the namespace-name or
       class-name found */
    NameKind lookup_unqualified(uint32_t name,
                                Optional<ScopeIndex &> scope = {},
                                Optional<bool &> dependent = {});
    /* [basic.lookup.elab]/2: an elaborated-type-specifier's identifier "is
       looked up according to [basic.lookup.unqual] but ignoring any
       non-type names that have been declared" */
    NameKind lookup_elaborated(uint32_t name);
    /* while on, lookups skip the names of no type */
    void types_only_lookups(bool on)
    {
        ignoring_non_types = on;
    }
    /* [basic.lookup.qual]/1: "lookup of the name preceding that :: considers
       only namespaces, types, and templates whose specializations are
       types": a variable, function or enumerator of that name, found first,
       is ignored; the same of a name after one :: in a nested-name-specifier
       (the _nested forms, for a name a :: follows) */
    NameKind lookup_unqualified_nested(uint32_t name,
                                       Optional<ScopeIndex &> scope = {},
                                       Optional<bool &> dependent = {});
    NameKind lookup_qualified_nested(ScopeIndex in, uint32_t name,
                                     Optional<ScopeIndex &> scope = {},
                                     Optional<bool &> dependent = {});
    /* [basic.lookup.qual]: the name in the namespace or class a
       nested-name-specifier named; *dependent says whether that depends on a
       template parameter, and then whether the name does (not given: it may) */
    NameKind lookup_qualified(ScopeIndex in, uint32_t name,
                              Optional<ScopeIndex &> scope = {},
                              Optional<bool &> dependent = {});

    struct RecordedLookup {
        uint32_t name;
        ScopeIndex from;
        bool qualified;
        NameKind found;
    };
    /* every lookup, for the parser's self-test only: the array grows by
       16 bytes per lookup, 8 MB for a TU with the standard headers */
    bool record_lookups = false;
    /* [impl.clang] -fms-compatibility: unqualified lookup examines the
       dependent base classes when nothing else has the name */
    bool dependent_bases_last = false;
    OwnedArray<RecordedLookup> lookups;

    /* what a tentative parse puts back: the declarations made since a mark */
    struct Mark {
        size_t journal;
        ScopeIndex current;
    };
    Mark journal_mark() const
    {
        return {.journal = journal.size(), .current = current_scope};
    }
    void rollback(Mark m);

    /* the module of the unit being read, one past the number of its first
       unit in this translation unit, and whether what is declared is
       exported ([module.interface]/2) */
    struct ReadModule {
        uint32_t module = 1;
        bool exporting = false;
    };
    const ReadModule &reading() const
    {
        return read_module;
    }
    void read(ReadModule of)
    {
        if (of.module != read_module.module)
            epoch++;
        read_module = of;
    }

    size_t declaration_count(ScopeIndex region) const
    {
        return scopes[region].declarations.size();
    }
    /* whether `name` was declared in region after its first `count` */
    bool declared_since(ScopeIndex region, size_t count, uint32_t name) const;

  private:
    /* the global namespace, made */
    void start();
    struct Declaration {
        uint32_t name;
        NameKind kind;
        /* the region of a namespace-name, or of a class-name's
           member-specification (0: none known) */
        ScopeIndex scope;
        /* a type or template that depends on a template parameter
           ([temp.dep.type]) */
        bool dependent = false;
        /* [basic.scope.namespace]/2: a namespace's declaration that is not
           exported: the module whose units see it (ReadModule); 0: all */
        uint32_t seen_in = 0;
    };
    /* a large region's declarations by name: the latest of each (index plus
       one), and the one before each */
    struct ByName {
        unordered_map<uint32_t, uint32_t> latest;
        OwnedArray<uint32_t> previous;
        /* the entries of the declarations added since the last call */
        void index(const OwnedArray<Declaration> &declarations);
    };
    struct Scope {
        ScopeKind kind;
        /* its ByName, counted from 1 (0: none yet; few regions are large) */
        mutable uint32_t by_name = 0;
        ScopeIndex enclosing;
        /* the first region outward, itself included, that is not local or
           is searched with another one */
        ScopeIndex beyond_local;
        /* a bit for each name declared here, by its number: none set, it has
           no such name */
        uint64_t names_present = 0;
        /* the template-heads in effect where it was first entered */
        uint32_t heads = 0;
        OwnedArray<Declaration> declarations;
        struct Searched {
            ScopeIndex region;
            bool concrete = false;
            /* a dependent base class: not examined by unqualified lookup */
            bool dependent = false;
        };
        /* inline and unnamed namespaces of this one, and the namespaces
           using-directives nominated in it: searched with it */
        OwnedArray<Searched> searched_with;
        /* a class template's: the regions of its specializations */
        OwnedArray<ScopeIndex> specializations;
        /* a class's region with all its members ([class.mem]/6), 0 when
           there is none yet */
        ScopeIndex complete = 0;
        /* the namespace's unnamed namespace, 0 when none yet
           ([namespace.unnamed]/1: every unnamed-namespace-definition of a
           scope extends the one) */
        ScopeIndex unnamed = 0;
        bool inline_namespace = false;
        bool dependent_base = false;
        /* a base the parser could not resolve to a class (an alias
           template's specialization, a decltype) */
        bool unknown_base = false;
    };
    /* the declarations of name in s, latest first, each as one past its
       index, 0 after the last:
           for (size_t i = latest_named(s, name); i;
                i = named_before(s, name, i))
       A large region is walked through its index (Scope::by_name), so
       nothing may be declared in s meanwhile. */
    size_t latest_named(const Scope &s, uint32_t name) const;
    size_t named_before(const Scope &s, uint32_t name, size_t i) const;
    static uint64_t name_bit(uint32_t name)
    {
        return uint64_t{1} << (name % 64);
    }
    /* a region that holds only its own declarations, unless it is searched
       with another one */
    static bool is_local(ScopeKind kind)
    {
        return kind == ScopeKind::Block ||
               kind == ScopeKind::FunctionPrototype ||
               kind == ScopeKind::TemplateParameter;
    }
    /* a declaration made in a region, and a region searched with another:
       journaled */
    void add(ScopeIndex to, const Declaration &d);
    void search_with(ScopeIndex in, Scope::Searched other);
    /* the first region outward from the current one that may have the name:
       the local ones that do not declare it are passed */
    ScopeIndex first_with(uint32_t name) const;
    OwnedObjects<Scope, ScopeIndex> scopes;
    mutable OwnedObjects<ByName> name_indexes;
    /* the region's, every declaration of it entered */
    ByName &names_of(const Scope &s) const;
    ScopeIndex current_scope = 0;
    ReadModule read_module;
    /* each change, to undo: a declaration added (where) or a scope searched
       with another (where, with the high bit) */
    OwnedArray<uint32_t> journal;
    /* by name: how often its declarations have changed, and how many of
       them are in local regions now */
    struct NameState {
        uint32_t changes = 0, local = 0;
    };
    OwnedArray<NameState> name_states;
    NameState state_of(uint32_t name) const
    {
        return name < name_states.size() ? name_states[name] : NameState{};
    }
    /* OPTIMIZATION: lookup_unqualified's last answers, by the name and the
       first region that may have it: the parser asks most names again, from
       other blocks.  An answer holds until a declaration of the name is made
       or undone; every other change of what a lookup sees counts in epoch */
    struct Answer {
        uint32_t name = 0, from = 0, changes = 0, epoch = 0;
        uint32_t flags = 0;
        ScopeIndex granting;
        ScopeIndex scope;
        NameKind found = NameKind::NotDeclared;
        bool declared = false, dependent = false;
    };
    static constexpr uint32_t answer_count = 2048;
    OwnedArray<Answer> answers;
    /* the last name asked, the region it was asked from and the number of its
       answer: a name is asked about several times where it is written */
    struct Asked {
        uint32_t name = 0;
        ScopeIndex from;
        uint32_t answer = 0;
    };
    Asked last_asked;
    uint32_t epoch = 1;
    /* by name: bit 0 = member template, bit 1 = member variable template,
       bit 2 = member class or alias template, bit 3 = member function or
       variable template */
    OwnedArray<uint8_t> member_template_names;
    Optional<const Declaration &> find(ScopeIndex in, uint32_t name,
                                       unsigned depth = 0,
                                       Optional<bool &> concrete = {}) const;
    Optional<const Declaration &> own_parameter(ScopeIndex in,
                                                uint32_t name) const;
    Optional<const Declaration &> nominated_within(ScopeIndex in,
                                                   uint32_t name) const;
    Optional<const Declaration &>
    find_uncached(ScopeIndex in, uint32_t name, unsigned depth,
                  Optional<bool &> concrete) const;
    /* [temp.class.spec.match]/1: the members of a specialization of a
       template only declared are one of its specializations'; the parser does
       not match the arguments.  A name is a member of such a base when all of
       them declare it, as the same; one found nowhere else is what those that
       have it agree it is. */
    Optional<const Declaration &> agreed_member(ScopeIndex of, uint32_t name,
                                                bool every,
                                                unsigned depth) const;
    Optional<const Declaration &>
    find_in_specializations(ScopeIndex in, uint32_t name,
                            unsigned depth = 0) const;
    /* find's memo of one lookup: per region, the depth at which a search
       of it found nothing (stamped with missed_lookup).  Using-directives
       can form cycles and diamonds, which the depth bound alone searches
       again and again; a region searched without a hit at a depth no
       deeper than this one finds nothing now either. */
    struct MissedRegion {
        uint32_t lookup = 0;
        uint32_t depth = 0;
        bool ignoring_bases = false;
    };
    mutable OwnedArray<MissedRegion> missed;
    mutable uint32_t missed_lookup = 0;
    /* find skips the names of no type (lookup_elaborated) */
    bool ignoring_non_types = false;
    /* [temp.dep]/4: "the scope of a dependent base class is not examined
       during unqualified name lookup" */
    mutable bool ignoring_dependent_bases = false;
    /* lookup_unqualified_nested: also keeps namespace-names */
    bool ignoring_non_scopes = false;

  public:
    /* [basic.lookup.udir]/1: "In a using-directive or
       namespace-alias-definition, during the lookup for a namespace-name or
       for a name in a nested-name-specifier only namespace names are
       considered" */
    bool namespaces_only = false;
};

/* ---- the parser ---------------------------------------------------------- */

struct ParserStatistics {
    uint64_t tokens = 0, nodes = 0;
    uint64_t tentative_parses = 0, rewinds = 0, rewound_tokens = 0;
    uint64_t lookups = 0;
    uint64_t unparsed = 0, erroneous = 0;
    /* declarations kept as tokens because they use grammar of a later step */
    uint64_t beyond_step = 0;
};

/* [lex.key] Table 5: StandardKeyword, keywords.h */

/* the keywords of an extension's own grammar (ext/extension-keywords.h),
   when the extension is on */
enum class ExtensionKeyword : uint8_t {
    None,
    Attribute,
    Restrict,
    Extension,
    Real,
    Imag,
    TypeTrait,
    TypeTransformation,
    Int128,
    Float128,
    Float16,
    Bfloat16,
    Fp16,
    Complex,
    Nullability,
    Offsetof,
    VaArg,
    BitCast,
    Convertvector,
    GenericSelection,
    Datasizeof,
    Atomic,
    BitInt,
    SourceLocation,
    SourceLocationValue,
    /* [dcl.fct.def.general]/8 __func__, __FUNCTION__, __PRETTY_FUNCTION__ */
    PredefinedName,
    Typeof,
    C11ThreadLocal,
    C11Noreturn,
    /* [ext:microsoft_declspec] __declspec, _declspec */
    Declspec,
    /* [ext:microsoft_unaligned] __unaligned, _unaligned */
    Unaligned,
    /* [ext:microsoft_uuidof] __uuidof, _uuidof */
    Uuidof,
    /* [ext:clang_ptrauth_qualifier] __ptrauth */
    Ptrauth,
    /* [ext:microsoft_seh] __try, __finally, __leave (and their _
       spellings, -fms-compatibility's) */
    SehTry,
    SehFinally,
    SehLeave,
    /* [ext:microsoft_calling_convention] __cdecl, __stdcall, __fastcall,
       __thiscall, __vectorcall (and their _ spellings) */
    CallingConvention,
    /* [ext:clang_c11_keywords] _Noreturn: the noreturn attribute */
    Noreturn,
    /* [ext:microsoft_type_keywords] __int64, _int64: long long */
    Int64,
    /* [ext:gnu_local_labels] __label__ */
    LocalLabel,
};

/*
 * What a declarator declares, as far as the grammar needs to know: the
 * first derivation applied to its declarator-id ([dcl.meaning]/1: the
 * declarator's parts bind as the grammar nests them, the suffixes of a
 * noptr-declarator before its ptr-operators).  A function-definition
 * needs a declarator whose first derivation is a function ([dcl.fct.def.general]).
 */
enum class Derivation : uint8_t {
    None,
    Pointer,
    Reference,
    MemberPointer,
    Array,
    Function
};

struct DeclaratorFacts {
    NodeIndex node = 0;
    /* in: no type-specifier is before the declarator, as only a
       constructor, destructor or conversion function has it */
    bool typeless = false;
    /* in: inside a declarator's parentheses */
    bool parenthesized = false;
    /* the declarator-id names a constructor ([class.ctor]/1) */
    bool constructor = false;
    /* the declarator-id, if there is one (an abstract-declarator has none) */
    TokenIndex id_first = 0, id_last = 0;
    bool has_id = false, qualified_id = false;
    /* the identifier the declarator declares, when it is one (0: none or
       qualified or an operator-function-id) */
    uint32_t name = 0;
    Derivation first = Derivation::None;
    /* first is Function: a parameter of it has a placeholder */
    bool placeholder_parameter = false;
    /* noptr-declarator parameters-and-qualifiers trailing-return-type */
    bool trailing_return = false;
    /* the function parameter scope of the declarator's last
       parameters-and-qualifiers ([basic.scope.param]/1) */
    bool has_parameters = false;
    ScopeIndex parameters = 0;
    /* the declarator-id is a qualified-id naming a member of a class the
       parser knows: the names after it are looked up in that class too
       ([basic.scope.class]/1, [class.mfct]/2, [class.static.data]/3) */
    bool has_member_of = false;
    ScopeIndex member_of = 0;
    /* the declarator-id is a template-id ([temp.expl.spec], partial
       specializations of variable templates): it declares no new name */
    bool template_id = false;
    /* ... id-expression: a declarator-id that declares a pack
       ([temp.variadic]/4) */
    bool pack = false;
};

/* what a decl-specifier-seq said that the rest of the declaration needs */
struct DeclSpecifierFacts {
    NodeIndex node = 0;
    bool typedef_ = false;
    TokenIndex typedef_at = 0;
    bool has_defining_type_specifier = false;
    /* a placeholder-type-specifier ([dcl.spec.auto]) */
    bool placeholder = false;
    /* [ext:gnu_auto_type]: ... written __auto_type */
    TokenIndex auto_type = 0;
    /* a class-specifier, enum-specifier or elaborated-type-specifier, which
       may be all a declaration declares ([dcl.pre]/5) */
    bool declares_type = false;
    /* in: a type-id's type-specifier-seq, not a defining-type-specifier-seq */
    bool type_specifier_seq = false;
    /* a new-type-id's: [impl.clang] ignored attributes may come before its
       type's name too (new [[clang::annotate_type("x")]] C) */
    bool leading_attributes = false;
    /* ... one in which a type definition is still parsed, for analysis to
       refuse (a conversion-type-id's, as clang) */
    bool definitions_parsed = false;
    /* how many decl-specifiers the sequence has */
    unsigned count = 0;
    /* in: [temp.res]/5's contexts, where a qualified-id that names a member
       of an unknown specialization is assumed to name a type */
    bool implicit_typename = false;
    /* ... nor can anything but a type be named: an exception-declaration's */
    bool only_type = false;
    /* in: a parameter-declaration's ([dcl.ambig.res]/1), and whether one
       before it in the clause could be no expression: then it is a parameter
       whatever its names are */
    bool of_parameter = false, after_parameter = false;
    /* in: an enum-base, after whose type a { or a ; follows */
    bool enum_base = false;
    /* in: an alias-declaration's type-id, whose first specifier is a type
       ([dcl.typedef]/2) */
    bool alias_type_id = false;
    /* out: a name in the sequence depends on a template parameter */
    bool dependent = false;
    /* [dcl.type.elab]/1: an elaborated-type-specifier, whether it has the
       form class-key attribute-specifier-seq_opt identifier, and where its
       attribute-specifier-seq is (an elaborated-type-specifier may have one
       only as the sole constituent of a declaration) */
    bool elaborated = false, elaborated_declaring_form = false;
    bool elaborated_attributes = false;
    /* out: the region of the class a type-name in the sequence names (0:
       none, or not known) */
    ScopeIndex type_region = 0;
    /* decl-specifier attribute-specifier-seq: the sequence ends with one */
    bool trailing_attributes = false;
    TokenIndex elaborated_attributes_at = 0;
    TokenIndex elaborated_at = 0;
    /* [dcl.friend], [class.static] */
    bool friend_ = false, static_ = false;
    TokenIndex friend_at = 0;
    /* in: the class whose member-declaration this is, when it has a name:
       that name before ( is a constructor's declarator-id ([class.ctor]/1),
       not a decl-specifier */
    uint32_t constructor_name = 0;
};

/* what an attribute-specifier-seq holds that the rules on its context
   check */
struct AttributeFacts {
    /* [dcl.attr.likelihood]: the attribute-tokens likely and unlikely */
    bool likely = false, unlikely = false;
    /* the first of the standard's attributes or an alignment-specifier:
       where it is and the subclause that says what it applies to */
    bool standard = false;
    TokenIndex standard_at = 0;
    const char *standard_subclause = "";
};

/* what a name at a place in the tokens is, to the grammar */
enum class NameClass : uint8_t {
    /* no identifier there */
    None,
    /* a type-name: a type-specifier */
    Type,
    /* declared, not as a type: where a declarator would start, or an
       id-expression */
    NotAType,
    /* not declared, or declared where the parser cannot see (a class's
       member, a template's): a later step's */
    Unknown,
    /* C::C or C::~C: the declarator-id of a constructor or destructor
       ([class.qual]/2: "the name is instead considered to name the
       constructor of class C") */
    Constructor,
    /* a member of an unknown specialization ([temp.dep.type]/6): T::x with
       T a template parameter.  [temp.res]/6: it "denotes a non-type"
       unless typename says otherwise or the context assumes a type
       ([temp.res]/5) */
    Dependent,
    /* a concept-name, with its template arguments: the type-constraint of
       a placeholder-type-specifier ([dcl.spec.auto]) */
    Concept,
};

/* the forms a declarator can take */
enum class DeclaratorForm : uint8_t {
    /* declarator: a declarator-id is required */
    Concrete,
    /* abstract-declarator_opt: no declarator-id ([dcl.name]) */
    Abstract,
    /* a parameter-declaration's: either ([dcl.fct]/3) */
    Either,
};

/*
 * The syntactic analysis of [lex.phases]/1.7: a function per nonterminal,
 * in the file of the subclause that defines it, each starting with the
 * productions it implements.
 *
 * A function returns its node (0 when an _opt production matched nothing).
 * When the tokens are not the production, it calls expected(), which notes
 * the first place and production that failed, and returns 0; the caller
 * returns too.  A declaration that failed is then either erroneous (its
 * diagnostic is issued) or, when it uses grammar a later step of
 * doc/PLAN-cxx-parse.md writes, kept as an unparsed node.
 */
/* the regions of explicit and partial specializations of class templates, by
   their template and by themselves: each template-id asks for one */
class SpecializationRegions
{
  public:
    struct Region {
        ScopeIndex primary;
        ScopeIndex region;
        TokenIndex first;
        TokenIndex end;
        Optional<uint32_t> older = none_value; /* of the same template */
    };
    void append(Region made)
    {
        auto at = static_cast<uint32_t>(regions.size());
        made.older = kept_in(newest, made.primary.index());
        regions.append(made);
        newest.insert_or_assign(made.primary.index(), at);
        by_region.insert_or_assign(made.region.index(), at);
    }
    /* `primary`'s, the newest first */
    Optional<const Region &> newest_of(ScopeIndex primary) const
    {
        return at(kept_in(newest, primary.index()));
    }
    Optional<const Region &> older_than(const Region &r) const
    {
        return at(r.older);
    }
    /* the template whose specialization has `region`, else `region` */
    ScopeIndex template_of(ScopeIndex region) const
    {
        if (auto r = at(kept_in(by_region, region.index())))
            return r->primary;
        return region;
    }
    void clone_from(const SpecializationRegions &other)
    {
        regions.clone_from(other.regions);
        newest.clone_from(other.newest);
        by_region.clone_from(other.by_region);
    }

  private:
    Optional<const Region &> at(Optional<uint32_t> i) const
    {
        if (!i)
            return none_value;
        return regions[*i];
    }
    OwnedArray<Region> regions;
    unordered_map<uint32_t, uint32_t> newest; /* by the scopes' numbers */
    unordered_map<uint32_t, uint32_t> by_region;
};

class Parser
{
  public:
    Parser(TokenStream &tokens, SyntaxTree &tree, DeclaredNames &names,
           DiagnosticConsumer &diagnostics);
    Parser(const Parser &) = delete;
    Parser &operator=(const Parser &) = delete;
    /* the attributes passed over whose arguments clang checks
       (at_ignored_attribute_specifier): their positions */
    OwnedArray<TokenIndex> unread_attributes;
    void share_from(const Parser &base)
    {
        /* [temp.names]/2 before C++20 */
        operator_templates = base.operator_templates;
        unit_begun = base.unit_begun;
        unit_mark = base.unit_mark;
        unit_first = base.unit_first;
        position = base.position;
        pending.clone_from(base.pending);
        in_export_declaration = base.in_export_declaration;
        enclosing_braces = base.enclosing_braces;
        debug_fallbacks = base.debug_fallbacks;
        unparsed_reasons.clone_from(base.unparsed_reasons);
        unknown_names_are_types = base.unknown_names_are_types;
        extension_diagnosed_at = base.extension_diagnosed_at;
        nesting = base.nesting;
        nesting_limit_exceeded = base.nesting_limit_exceeded;
        nesting_limit_at = base.nesting_limit_at;
        declaration_speculations = base.declaration_speculations;
        speculation_limit = base.speculation_limit;
        speculation_limit_exceeded = base.speculation_limit_exceeded;
        failure = base.failure;
        standard_attributes_first = base.standard_attributes_first;
        unread_attributes.clone_from(base.unread_attributes);
        last_type_region = base.last_type_region;
        qualifier_dependent = base.qualifier_dependent;
        lookup_in_member_scope = base.lookup_in_member_scope;
        collecting_members = base.collecting_members;
        member_declarator_context = base.member_declarator_context;
        explicit_object_ok = base.explicit_object_ok;
        explicit_object_clause = base.explicit_object_clause;
        member_class_name = base.member_class_name;
        friend_names.clone_from(base.friend_names);
        speculation = base.speculation;
        recovery_level = base.recovery_level;
        block_scope = base.block_scope;
        greater_is_operator = base.greater_is_operator;
        split_active = base.split_active;
        split_rest = base.split_rest;
        parameters_implicit_typename = base.parameters_implicit_typename;
        type_id_only = base.type_id_only;
        template_scope = base.template_scope;
        explicit_declaration = base.explicit_declaration;
        explicit_instantiation_ = base.explicit_instantiation_;
        single_declarator_scope = base.single_declarator_scope;
        last_qualifier_name = base.last_qualifier_name;
        specialization_regions.clone_from(base.specialization_regions);
        counters = base.counters;
        keyword_kinds.clone_from(base.keyword_kinds);
        extension_kinds.clone_from(base.extension_kinds);
    }

    /* [basic.link]: translation-unit; the tree's root */
    NodeIndex translation_unit();
    /* the declarations up to the tokens' end, of a translation unit that
       translation_unit() then finishes once the tokens go on
       (TokenStream::resume; not a module unit, unless there were none);
       their nodes */
    void prefix_declarations(OwnedArray<NodeIndex> *out);
    /* declarations up to the end, and those of the builtins they name */
    void declarations_to_end();
    /* the module- and import-declarations a unit is known to have, read
       before it for the units they import, and no part of it: it has them
       again */
    void units_ahead(OwnedArray<NodeIndex> *out);
    bool unit_begun = false;
    size_t unit_mark = 0;
    TokenIndex unit_first = 0;
    /* [module] */
    bool at_phase4_keyword(PreprocessingTokenKind kind, unsigned ahead = 0);
    bool at_module_declaration();
    bool at_private_module_fragment();
    bool at_global_module_fragment();
    NodeIndex module_name();
    NodeIndex module_partition();
    NodeIndex module_declaration();
    NodeIndex module_import_declaration();
    void imported_unit();
    uint32_t module_read(ModuleUnitNumber unit) const;
    void translation_unit_declarations();
    void precompiled_unit_declarations();
    NodeIndex export_declaration();
    void module_unit();
    void module_purview();
    /* [basic.link]/2: what ends each part of a module unit */
    enum class ModulePartEnd : uint8_t {
        ModuleDeclaration, /* a global module fragment's */
        PrivateFragment,   /* the purview's */
        TranslationUnit,
    };
    void declaration_seq_until(ModulePartEnd part_end);
    bool in_export_declaration = false;

    ParserStatistics statistics();

    TokenStream &tokens;
    SyntaxTree &tree;
    DeclaredNames &names;
    DiagnosticConsumer &diagnostics;

    /* the implementation, one file per subclause */

    /* ---- parse/parser.cpp: the tokens, building nodes, tentative parsing */
    TokenIndex position = 0;
    const Token &peek(unsigned ahead = 0)
    {
        if (split_active && !ahead)
            return split_rest;
        return tokens[position + ahead];
    }
    bool at(PreprocessingOpOrPunc op, unsigned ahead = 0)
    {
        const Token &t = peek(ahead);
        return t.kind == TokenKind::OperatorOrPunctuator && t.op_or_punc == op;
    }
    bool at(StandardKeyword k, unsigned ahead = 0)
    {
        return keyword_of(peek(ahead)) == k;
    }
    bool at_identifier(unsigned ahead = 0)
    {
        return peek(ahead).kind == TokenKind::Identifier;
    }
    bool at_end()
    {
        return tokens.at_end(position);
    }
    void consume()
    {
        split_active = false;
        position++;
    }
    StandardKeyword keyword_of(const Token &t) const
    {
        if (t.kind != TokenKind::Keyword || t.keyword < 0 ||
            static_cast<size_t>(t.keyword) >= keyword_kinds.size())
            return StandardKeyword::None;
        return keyword_kinds[static_cast<size_t>(t.keyword)];
    }
    ExtensionKeyword extension_keyword_of(const Token &t) const
    {
        if (t.kind != TokenKind::Keyword || t.keyword < 0 ||
            static_cast<size_t>(t.keyword) >= extension_kinds.size())
            return ExtensionKeyword::None;
        ExtensionKeyword k = extension_kinds[static_cast<size_t>(t.keyword)];
        return k;
    }
    bool at(ExtensionKeyword k, unsigned ahead = 0)
    {
        return extension_keyword_of(peek(ahead)) == k;
    }
    bool at_expression_extension_keyword();
    bool has(Extension e) const
    {
        return tokens.files.behavior.has(e);
    }

    /* the children of the node being built: a function notes where its own
       begin, adds them, and makes its node of everything after that mark */
    OwnedArray<SyntaxChild> pending;
    size_t begin_node() const
    {
        return pending.size();
    }
    void add(NodeIndex n)
    {
        if (n)
            pending.append(SyntaxChild::node(n));
    }
    void add_token()
    {
        pending.append(SyntaxChild::token(position));
        split_active = false;
        position++;
    }
    /* how many namespace-bodies and linkage-specification braces enclose
       the current declaration: a '}' outside the declaration ends them */
    unsigned enclosing_braces = 0;
    /* -fcxx-debug-fallbacks: why each declaration was not parsed */
    bool debug_fallbacks = false;
    /* why each declaration kept as tokens (unparsed) was not parsed: where
       the parse failed and what it expected there, for the diagnostic
       that reports it (driver/compile.cpp) */
    struct UnparsedReason {
        TokenIndex first = 0, at = 0;
        /* (none: "") */
        const char *expected = "", *subclause = "";
        bool later_step = false;
    };
    OwnedArray<UnparsedReason> unparsed_reasons;
    /* [dcl.ambig.res]/2's second reading (ambiguity-resolution.cpp): a name the
       parser cannot classify is taken for a type-name, to see whether the
       tokens could be a type-id at all */
    bool unknown_names_are_types = false;
    /* class_or_decltype parses a mem-initializer-id: an identifier no
       lookup finds is one ([class.base.init]/2's identifier) */
    bool in_mem_initializer_id = false;
    /* [ext:clang_later_edition_features] the last token a later edition's
       extension was diagnosed at: a tentative parse that is read again does
       not diagnose it twice */
    TokenIndex extension_diagnosed_at;
    /* whether to diagnose the extension of a later edition at `at`: when
       this edition has not got feature and it is not diagnosed yet */
    bool later_edition_extension(LanguageFeature feature, TokenIndex at);
    void fold_extension(TokenIndex ellipsis);
    /* how deeply the expressions and initializers being parsed nest
       ([implimits]/2), and the most this implementation accepts */
    unsigned nesting = 0;
    static constexpr unsigned nesting_limit = 1024;
    /* the concept last defined: still a concept-name when its
       constraint-expression did not parse */
    uint32_t defined_concept = 0;
    /* whether the last template-head read has a pack before its last
       parameter, and the undeclared name its requires-clause names */
    bool pack_not_last = false;
    Optional<TokenIndex> undeclared_constraint;
    /* the current declaration went past the limit, at this token: its
       diagnostic is this one, whatever a tentative parse made of it */
    bool nesting_limit_exceeded = false;
    TokenIndex nesting_limit_at = 0;
    /* the token before which an expression-statement's missing ';' was
       reported (0: none) */
    TokenIndex without_semicolon = 0;
    /* the tentative parses of the current declaration, and the most it may
       make: past them it is refused as nesting past the limit is (a
       grammar that backtracks exponentially fails, it does not hang) */
    uint32_t declaration_speculations = 0;
    uint32_t speculation_limit = 1u << 20;
    bool speculation_limit_exceeded = false;
    /* [implimits]/2: counts one more level for the caller's scope (level);
       past the limit the parse fails, and 0 is returned */
    bool nesting_within_limit(const char *what);
    struct NestingLevel {
        Parser &p;
        explicit NestingLevel(Parser &p) : p(p)
        {
            p.nesting++;
        }
        ~NestingLevel()
        {
            p.nesting--;
        }
    };
    /* the token if it is op: added, true */
    bool accept(PreprocessingOpOrPunc op);
    bool accept(StandardKeyword k);
    bool accept(ExtensionKeyword k);
    /* the node of the children since mark, added to the pending children
       in their place */
    NodeIndex finish_node(SyntaxKind kind, size_t mark, TokenIndex first_token,
                          SyntaxFacts facts = {});
    /* SyntaxFact::Plain of a node of the children since `mark`: the first is
       plain, and the second, if any, an identifier or plain; no others */
    SyntaxFacts plain_since(size_t mark);
    /* item ..._opt , item ..._opt , ...: each item parsed by item(),
       then after(), which may fail the parse (both return false when
       failed()); the list is a node of kind list only if it has more than
       one item or an ellipsis, a lone item passes through */
    template <typename Item, typename After>
    bool comma_list(SyntaxKind list, Item item, After after)
    {
        size_t mark = begin_node();
        TokenIndex first = position;
        unsigned count = 0;
        bool ellipsis = false;
        for (;;) {
            item();
            if (failed())
                return false;
            count++;
            if (accept(PreprocessingOpOrPunc::Ellipsis))
                ellipsis = true;
            after();
            if (failed())
                return false;
            if (!accept(PreprocessingOpOrPunc::Comma))
                break;
        }
        if (count > 1 || ellipsis)
            finish_node(list, mark, first);
        return true;
    }
    template <typename Item> bool comma_list(SyntaxKind list, Item item)
    {
        return comma_list(list, item, [] {});
    }

    /* ---- failure: the first place the tokens were not the grammar */
    struct FailureState {
        bool failed = false;
        /* the declaration uses grammar of a later step */
        bool beyond_step = false;
        /* beyond_step: the parsing function that met it (-fcxx-debug-fallbacks) */
        const char *beyond_where = "";
        TokenIndex at = 0;
        const char *expected = "", *subclause = "";
        /* parse_expected: "expected WHAT"; parse_violation: a rule the
           tokens break, quoted */
        DiagnosticId id = DiagnosticId::ParseExpected;
        /* a violation whatever the names in the declaration are (a type, a
           template, a later step's entity): the declaration is erroneous
           even when it named something the parser does not know */
        bool whatever_the_names = false;
        /* a ';' is where a braced-init-list lacks its '}' */
        bool unclosed_list = false;
    } failure;
    bool failed() const
    {
        return failure.failed;
    }
    /* "expected WHAT ([SUBCLAUSE])" at the current token; returns 0 */
    NodeIndex expected(const char *what, const char *subclause);
    /* the diagnostic of a failure, at token `at` */
    void report(const FailureState &failed, TokenIndex at);
    /* the tokens use grammar a later step writes (a template, an operator
       name, an attribute, an extension's keyword ...): returns 0 */
    NodeIndex beyond_this_step(const char *where = port::caller_function());
    /* the tokens are the grammar but break a rule on its form (quoted, of
       subclause), at token at; returns 0 */
    NodeIndex violates(const char *rule, const char *subclause, TokenIndex at);
    /* ... for the qualified-id of `length` tokens at `first`, before a '<',
       whose name lookup finds and no template has */
    NodeIndex no_template_named(TokenIndex first, uint32_t length);
    /* (its message, which the failure state names) */
    OwnedBuffer unnamed_template;
    /* the name before a '<' is dependent and not written template */
    bool type_argument_follows();
    /* [ext:gnu_auto_type]: __auto_type is a variable's type only */
    NodeIndex auto_type_misplaced(TokenIndex at);
    /* violates, for a rule on the tokens alone: no reading of the names
       before them makes the tokens well-formed (failure.whatever_the_names) */
    /* `rule` is violated at `at`: reported, and the parse goes on */
    void violation(const char *rule, const char *subclause, TokenIndex at);
    NodeIndex violates_whatever_the_names(const char *rule,
                                          const char *subclause, TokenIndex at);

    /*
     * A parse that may turn out not to be what the tokens are: the rules
     * worded "could possibly be" ([dcl.ambig.res], [stmt.ambig]) try one
     * reading first.  Unless commit() is called, leaving the region puts
     * the position, the pending children, the tree, the failure state and
     * the declared names' lookups back, and discards the diagnostics
     * issued in it.
     */
    class TentativeParse
    {
      public:
        explicit TentativeParse(Parser &p);
        ~TentativeParse();
        TentativeParse(const TentativeParse &) = delete;
        TentativeParse &operator=(const TentativeParse &) = delete;
        void commit();

      private:
        Parser &p;
        TokenIndex position;
        size_t pending, nodes, messages, errors, lookups, splits, deferrals;
        bool split_active;
        Token split_rest;
        DeclaredNames::Mark names;
        FailureState failure;
        TokenIndex extension_diagnosed_at;
        bool committed = false;
    };

    /* ---- parse/parser.cpp: scaffolding */
    /* one declaration's tokens as an unparsed node: up to the ';' or the
       '}' that ends it, brackets balanced */
    NodeIndex unparsed_declaration();
    void report_fallback(TokenIndex first, const FailureState &failed_with);
    /* tokens up to (not including) one of stops outside all brackets, as an
       unparsed node: a part of the grammar not written yet (an expression,
       an initializer-clause); 0 if there are none */
    NodeIndex unparsed_until(const PreprocessingOpOrPunc *stops,
                             size_t stop_count);
    /* a bracketed group, ( ) [ ] or { }, at the current token, as an
       unparsed node of all its tokens */
    NodeIndex unparsed_group();
    /* the lookahead after the bracketed group that starts at
       tokens[ahead], its brackets balanced (ahead itself if no bracket
       opens there) */
    unsigned group_end(unsigned ahead);

    /* ---- [dcl.attr.grammar] */
    /* an attribute-specifier starts at tokens[ahead]: [[ or alignas */
    /* OPTIMIZATION: asked wherever an attribute may be, which is nearly
       never one: most tokens there are a name, a literal or an operator */
    bool at_attribute_specifier(unsigned ahead = 0)
    {
        const Token &t = peek(ahead);
        if (t.kind == TokenKind::OperatorOrPunctuator)
            return t.op_or_punc == PreprocessingOpOrPunc::LeftBracket &&
                   at(PreprocessingOpOrPunc::LeftBracket, ahead + 1);
        return t.kind == TokenKind::Keyword &&
               (keyword_of(t) == StandardKeyword::Alignas ||
                at_gnu_attribute(ahead)); /* [ext.gnu] */
    }
    /* the lookahead after an attribute-specifier-seq_opt at tokens[ahead],
       its brackets balanced, without parsing it */
    unsigned attribute_specifier_seq_end(unsigned ahead);
    /* attribute-specifier-seq_opt: 0 when there is none; with
       appertains_to_type it is one that appertains to a type */
    NodeIndex attribute_specifier_seq(bool appertains_to_type = false);
    NodeIndex attribute_specifier(AttributeFacts &facts);
    NodeIndex attribute(bool using_prefix, AttributeFacts &facts);
    bool at_attribute_identifier(unsigned ahead = 0);
    NodeIndex balanced_token_seq(PreprocessingOpOrPunc closing);
    /* [dcl.attr.grammar]/7: [[ where no attribute-specifier can be */
    NodeIndex misplaced_attribute_brackets();

    /* ---- ext/gnu/attribute.cpp: __attribute__ (( ... )) */
    bool at_gnu_attribute(unsigned ahead = 0);
    NodeIndex gnu_attribute_specifier();
    /* an attribute-specifier of attributes the parser passes over
       (declaration/attribute-specifier.cpp) */
    bool at_ignored_attribute_specifier();
    bool at_ignored_attributes_before_name();
    bool at_ignored_gnu_attribute_specifier();
    bool at_annotation(unsigned ahead);
    bool at_annotation(unsigned ahead, std::string_view name);
    bool at_named_lock(unsigned ahead, std::string_view name);
    NodeIndex gnu_attribute();
    bool is_gnu_namespace(unsigned ahead);
    bool has_gnu_meaning(unsigned scope, unsigned name);
    bool gnu_attribute_known(unsigned ahead);
    bool gnu_attribute_has_effect(unsigned ahead);
    bool at_gnu_scoped_attributes();
    NodeIndex gnu_scoped_attribute_specifier();
    NodeIndex microsoft_declspec();
    NodeIndex gnu_attributes_opt();
    bool at_availability();
    NodeIndex clang_availability_arguments();
    bool standard_attributes_first = false;
    /* ---- ext/gnu/extension-keyword.cpp: __extension__ before a
       declaration (alternative parses what follows) or an expression */
    NodeIndex gnu_extension_prefixed(NodeIndex (Parser::*alternative)());
    /* inline or static, ignored before a declaration with template */
    NodeIndex ignored_specifier_prefixed();
    NodeIndex gnu_extension_expression();
    /* ---- ext/gnu/asm-statement.cpp: asm volatile ("..." : out : in : clobbers); */
    NodeIndex gnu_asm_statement();
    NodeIndex gnu_local_label_declaration();
    NodeIndex gnu_asm_operand();
    bool gnu_asm_string(const char *what);
    /* ---- ext/gnu/labels-as-values.cpp: &&label, goto *p; */
    NodeIndex gnu_label_address();
    NodeIndex gnu_computed_goto(size_t mark, TokenIndex first);
    /* [ext:microsoft_seh] __try ... __except/__finally, __leave; */
    NodeIndex microsoft_seh_try_statement();
    NodeIndex microsoft_seh_leave_statement();
    /* ---- ext/gnu/designated-initializers.cpp: { [1] = x, .a.b = y } */
    bool gnu_initializer_list_needed();
    NodeIndex gnu_initializer_list();
    /* ---- ext/gnu/compound-literal.cpp: ( type-id ) { ... } */
    NodeIndex gnu_compound_literal(size_t mark, TokenIndex first);
    NodeIndex gnu_conditional_omitted(size_t mark, TokenIndex first,
                                      Optional<bool &> conditional);
    /* ---- ext/clang/type-traits.cpp: __is_same(T, U), __remove_cv(T) */
    NodeIndex clang_type_trait_expression();
    NodeIndex clang_type_transformation();
    /* ---- ext/gnu/offsetof.cpp: __builtin_offsetof(T, a.b[1]) */
    NodeIndex gnu_offsetof_expression();
    /* ---- ext/clang/bit-cast.cpp: __builtin_bit_cast(T, e) */
    NodeIndex gnu_va_arg_expression();
    NodeIndex clang_bit_cast_expression();
    /* ---- ext/clang/convertvector.cpp: __builtin_convertvector(e, T) */
    NodeIndex clang_convertvector_expression();
    /* ---- ext/clang/generic-selection.cpp: _Generic(e, T: x, default: y) */
    bool generic_controlling_type();
    NodeIndex clang_generic_association();
    NodeIndex clang_generic_selection();
    /* ---- ext/clang/source-location.cpp: __builtin_source_location() */
    NodeIndex clang_source_location_expression();
    /* ---- ext/microsoft/uuidof.cpp: __uuidof(T), __uuidof(e) */
    NodeIndex microsoft_uuidof_expression();
    /* ---- ext/gnu/typeof.cpp: typeof(e), typeof(T) */
    NodeIndex gnu_typeof_specifier();
    /* ---- ext/clang/atomic.cpp: _Atomic(T) */
    NodeIndex clang_atomic_type_specifier();
    /* ---- ext/clang/ptrauth-qualifier.cpp: __ptrauth(k, a, d) */
    bool at_ptrauth_qualifier();
    NodeIndex clang_ptrauth_qualifier();
    /* ---- ext/clang/bit-int.cpp: _BitInt(N) */
    NodeIndex clang_bit_int_type_specifier();
    /* [ext:clang_pack_indexing] identifier ... [ constant-expression ] */
    bool pack_index_follows();
    bool initializer_after_pack_index();
    NodeIndex clang_pack_index(SyntaxKind kind);
    NodeIndex clang_block_literal();
    NodeIndex clang_objective_c_interface();
    /* ---- ext/gnu/asm-label.cpp: declarator asm ( "name" ) attributes */
    bool gnu_declarator_suffix_follows(const DeclaratorFacts &facts);
    NodeIndex gnu_declarator_suffix(size_t mark, TokenIndex first,
                                    DeclaratorFacts &facts);

    /* ---- [dcl.pre] */
    NodeIndex declaration_seq(bool until_closing_brace);
    NodeIndex declaration();
    NodeIndex declaration_alternative();
    /* [intro.compliance]/2.2: a declaration (or member-declaration) that
       does not parse is kept as its tokens, erroneous or unparsed, and the
       next one starts after it */
    NodeIndex recover_declaration(NodeIndex (Parser::*alternative)());
    NodeIndex block_or_function_declaration();
    NodeIndex simple_declaration_rest(size_t mark, TokenIndex first,
                                      const DeclSpecifierFacts &specifiers,
                                      bool attributes);
    /* [dcl.struct.bind]: ref-qualifier_opt [ identifier-list ], each
       identifier declared */
    bool structured_binding_follows();
    bool structured_binding_after_pointers();
    NodeIndex structured_binding_identifiers();
    NodeIndex static_assert_declaration();
    NodeIndex alias_declaration();
    NodeIndex attribute_declaration();

    /* ---- [dcl.enum], [enum.udecl] */
    /* an opaque-enum-declaration starts here: enum-key
       attribute-specifier-seq_opt enum-head-name, then ; or an enum-base
       that ends with ; */
    bool opaque_enum_declaration_follows();
    NodeIndex opaque_enum_declaration();
    /* enum-specifier or elaborated-enum-specifier in a decl-specifier-seq */
    NodeIndex enum_specifier_or_elaborated(DeclSpecifierFacts &facts);
    NodeIndex enumerator_list(bool scoped, ScopeIndex region);
    /* to the ',' or '}' after an enumerator that did not end */
    void skip_to_enumerator_end();
    NodeIndex using_enum_declaration();

    /* ---- [namespace.udecl], [dcl.asm] */
    NodeIndex using_declaration();
    NodeIndex attributed_using_declaration(unsigned using_);
    NodeIndex using_declarator();
    NodeIndex asm_declaration();

    /* ---- [dcl.spec], [dcl.type], [dcl.type.simple], [dcl.type.elab] */
    /* unknown_names: a name the parser cannot classify counts as one */
    bool at_decl_specifier(bool unknown_names);
    bool ends_declarator_id(unsigned ahead);
    NodeIndex decl_specifier_seq(DeclSpecifierFacts &facts,
                                 bool type_specifiers_only);
    /* the name at tokens[ahead ...]: ::_opt (identifier ::)* identifier,
       looked up; *length is how many tokens it has.  With template_ids, a
       name followed by < is unknown (a template-id is P7's);
       in_expression: a member of a dependent specialization is no type
       ([temp.res]/6) */
    NameClass classify_name(unsigned ahead, unsigned *length,
                            bool template_ids = true,
                            bool in_expression = false);
    NodeIndex simple_type_specifier_with_name();
    ScopeIndex last_type_region = 0;
    NodeIndex elaborated_or_class_specifier(DeclSpecifierFacts &facts);
    /* explicit ( constant-expression ) ([dcl.fct.spec]) */
    NodeIndex explicit_specifier();
    NodeIndex decltype_specifier();

    /* ---- [expr.prim.id], [expr.prim.id.qual] */
    /* nested-name-specifier_opt: 0 if none; *scope is the namespace or
       class it names when it names one, *known whether every name in it
       was found; qualifier_dependent: it names a type that depends on a
       template parameter ([temp.dep.type]), whose members are members of
       an unknown specialization */
    NodeIndex nested_name_specifier(ScopeIndex *scope, bool *known,
                                    bool template_ids = true,
                                    bool member = false);
    bool qualifier_dependent = false;
    bool nested_name_specifier_follows(unsigned ahead);
    NodeIndex declarator_id(DeclaratorFacts &facts);

    /* ---- [dcl.decl], [dcl.name], [dcl.fct] */
    /* declares the identifier a declarator declares (facts.name) */
    void declare_declarator(const DeclSpecifierFacts &specifiers,
                            const DeclaratorFacts &facts);
    NodeIndex init_declarator_list(const DeclSpecifierFacts &specifiers,
                                   DeclaratorFacts &first);
    NodeIndex init_declarator(const DeclSpecifierFacts &specifiers,
                              DeclaratorFacts &facts, bool first);
    NodeIndex declarator(DeclaratorForm form, DeclaratorFacts &facts);
    NodeIndex ptr_declarator(DeclaratorForm form, DeclaratorFacts &facts);
    NodeIndex noptr_declarator(DeclaratorForm form, DeclaratorFacts &facts);
    bool parenthesis_could_be_initializer();
    bool at_ptr_operator();
    bool at_ptr_operator_at(unsigned ahead);
    NodeIndex ptr_operator(Derivation *kind);
    NodeIndex cv_qualifier_seq();
    /* *parameters: the function parameter scope it made */
    NodeIndex parameters_and_qualifiers(Optional<ScopeIndex &> parameters = {});
    bool parameters_follow(DeclaratorForm form);
    /* whether the declarator-id of `facts` is a member its class declares as
       an object */
    bool names_data_member(const DeclaratorFacts &facts);
    bool declared_for_member(const DeclaratorFacts &facts, uint32_t name);
    bool parameter_types_implied(const DeclaratorFacts &facts);
    NodeIndex parameter_declaration_clause(Optional<bool &> placeholder = {});
    /* certain: whether a parameter-declaration before it could be no
       expression, and out: or this one */
    NodeIndex parameter_declaration(Optional<bool &> placeholder = {},
                                    Optional<bool &> certain = {});
    bool operand_undeclared(unsigned ahead);
    NodeIndex trailing_return_type();
    bool after_placeholder(size_t mark, TokenIndex first) const;
    NodeIndex type_id();
    NodeIndex noexcept_specifier();
    /* [except.spec] of C++17 and earlier: throw ( type-id-list_opt ) */
    NodeIndex dynamic_exception_specification();

    /* ---- [class.pre], [class.mem], [class.derived], [class.base.init] */
    /* class-head's base-clause_opt, { member-specification_opt }: the
       class's region is made by the caller */
    NodeIndex base_clause(ScopeIndex derived);
    NodeIndex base_specifier(ScopeIndex derived);
    void add_argument_bases(ScopeIndex derived, TokenIndex first,
                            bool concrete);
    /* the classes among the template arguments of the type-id at
       [first, end), appended to classes */
    void collect_argument_classes(TokenIndex first, TokenIndex end,
                                  OwnedArray<ScopeIndex> &classes,
                                  bool outermost = false);
    /* the default type-ids of the type-parameters whose template is read */
    struct DefaultType {
        uint32_t name;
        TokenIndex first, end;
    };
    OwnedArray<DefaultType> default_types;
    /* a class template with a type-parameter as its base: a class the
       parameter's default names, a base of what derives from a
       specialization */
    struct DefaultBase {
        ScopeIndex primary;
        ScopeIndex argument;
    };
    OwnedArray<DefaultBase> default_bases;
    void record_default_base(ScopeIndex derived, TokenIndex first);
    /* a typedef-name of a specialization whose bases the parser does not
       know (using X = Helper<Base>, Helper deriving from its parameter):
       a class among its arguments, a base of what derives from X */
    struct AliasArgument {
        uint32_t name;
        ScopeIndex primary;
        ScopeIndex argument;
    };
    OwnedArray<AliasArgument> alias_arguments;
    void record_alias_arguments(uint32_t name, ScopeIndex region,
                                NodeIndex type);
    /* class-or-decltype; *region: the class it names, if the parser knows
       it (0 if not) */
    NodeIndex class_or_decltype(ScopeIndex *region);
    /* { member-specification_opt } of the class name (0: unnamed) whose
       region is region, in two passes ([class.mem]/6) */
    NodeIndex class_body(uint32_t name, ScopeIndex region, bool specialization);
    NodeIndex member_specification();
    NodeIndex member_declaration();
    NodeIndex clang_friend_type_declaration(size_t mark, TokenIndex first);
    NodeIndex member_declaration_alternative();
    NodeIndex member_declarator(const DeclSpecifierFacts &specifiers,
                                size_t mark, TokenIndex first, bool first_one,
                                bool *definition, bool &placeholder_parameter);
    /* virt-specifier-seq_opt: 0 when there is none */
    void virt_specifier_extension();
    NodeIndex virt_specifier_seq();
    bool at_virt_specifier(unsigned ahead = 0);
    /* an identifier with the special meaning word ([lex.name]/2 Table 4) */
    bool spelled(const char *word);
    bool at_word(const char *word, unsigned ahead = 0);
    bool names_compiler_builtin(uint32_t name);
    /* unqualified lookup of name finds nothing, and nothing the parser did
       not read could declare it: the name is undeclared, not a later
       step's (in_template: also in a template that is no class template's
       member, where only the parser's diagnostic reports it; type_name: a
       type-name of a decl-specifier, in any template or class) */
    bool is_reserved(TokenIndex identifier) const;
    bool undeclared_for_certain(uint32_t name, bool in_template = false,
                                bool type_name = false);
    bool undeclared_before_less(uint32_t name);
    /* [impl.clang]: with -fms-compatibility the undeclared name, in a member
       of a class template, is taken for a member of a dependent base (the
       analysis says whether there is one) */
    bool names_dependent_base_member(uint32_t name);
    bool typename_implied() const;
    /* whether a declaration kept as tokens may declare the name: one of
       them spells it, or a using or namespace may bring names in; true
       when there are too many to look through */
    bool unparsed_may_declare(uint32_t name) const;
    /* the names of a qualified declarator-id's class are looked up now
       ([basic.lookup.qual]/3), without the scopes around the declaration
       (a friend's class) the parser does not chain to them */
    bool lookup_in_member_scope = false;
    /* ( at tokens[ahead] begins a constructor's parameters ([class.ctor]) */
    bool constructor_parameters_follow(unsigned ahead);
    unsigned template_id_length(unsigned ahead);
    NodeIndex ctor_initializer();
    NodeIndex mem_initializer();
    /* the first pass over a member-specification: only the names its
       member-declarations declare; the complete-class contexts are skipped */
    bool collecting_members = false;
    /* a class-specifier is being parsed once: its complete-class contexts
       are left in `deferred` and parsed when the outermost class closes
       (class_body); collecting_members is on while they are skipped */
    enum class DeferredKind : uint8_t {
        FunctionBody,
        DefaultArgument,
        Initializer,
        NoexceptOperand,
        /* a throw's: not read later, the class takes two passes */
        TypeIdList,
    };
    struct Deferred {
        DeferredKind kind = DeferredKind::FunctionBody;
        bool implicit_typename = false, member_declarator = false,
             explicit_object = false;
        NodeIndex node;
        TokenIndex first, end;
        ScopeIndex scope, parameters;
        bool has_parameters = false;
        uint32_t member_class_name = 0;
        unsigned enclosing_braces = 0, complete_contexts = 0;
        /* the scope's declarations when the part was skipped */
        size_t declarations = 0;
        Optional<ScopeIndex> template_scope;
        /* the template heads around it, in deferred_heads
           (DeclaredNames::template_parameters_in_effect) */
        size_t heads = 0, head_count = 0;
    };
    bool deferring = false;
    OwnedArray<Deferred> deferred;
    OwnedArray<ScopeIndex> deferred_heads;
    void defer(DeferredKind kind, NodeIndex node, TokenIndex first,
               bool has_parameters = false, ScopeIndex parameters = {});
    bool parse_deferred(const Deferred &d);
    bool class_body_once(uint32_t name, ScopeIndex region, NameKind injected);
    void skipped_initializer();
    /* a member-declaration's declarator is being parsed: its default
       arguments are complete-class contexts */
    bool member_declarator_context = false;
    /* [dcl.fct]/6 (C++23): the next parameter-declaration may begin with
       `this` (a parameter of a function declarator's clause) */
    bool explicit_object_ok = false;
    /* ... the declarator being parsed is a function's: its clause's first
       parameter may be one (parameters_and_qualifiers sets it) */
    bool explicit_object_clause = false;
    /* the class whose member-specification is being parsed directly: what
       a nested-name-specifier-less constructor name is */
    uint32_t member_class_name = 0;

    /* ---- [over.oper], [over.literal], [class.conv.fct] */
    /* operator-function-id, literal-operator-id or conversion-function-id
       at operator */
    NodeIndex operator_unqualified_id(bool template_keyword = false);
    NodeIndex conversion_type_id();

    /* ---- [dcl.init], [dcl.fct.def.general] */
    NodeIndex initializer();
    NodeIndex initializer_clause();
    NodeIndex braced_init_list();
    /* a braced-init-list where C++03 has none (anywhere but in the = { }
       of an aggregate's initializer): when one starts here in an edition
       without list-initialization, the parse fails as an extension's */
    bool list_initialization_missing();
    /* in_braces: a braced-init-list's, whose ',' before the '}' is not
       the list's */
    NodeIndex initializer_list(bool in_braces);
    NodeIndex designated_initializer_list();
    /* the declarator is the function-definition's: its parameters' scope
       goes on through the body ([basic.scope.param]/1) */
    NodeIndex function_body(const DeclaratorFacts &declarator,
                            bool member = false);

    /* ---- [stmt] */
    /* statement, with the recovery of [intro.compliance]/2.2: a statement
       that does not parse is kept as its tokens, either erroneous (its
       diagnostic issued) or unparsed (a later step's grammar), and the
       next statement starts after it.  Only where no tentative parse other
       than the enclosing statement's or declaration's is open: inside one,
       the statement's failure is the reading's. */
    NodeIndex statement();
    Optional<NodeIndex> statement_attempt(FailureState &failed_with);
    /* the statement without recovery */
    NodeIndex statement_alternative();
    /* the tokens of the statement at the current token, to its ';' or the
       '}' of its last substatement, as one unparsed node; *ended: it
       stopped at such a ';' or '}', not at an enclosing '}' or the end */
    NodeIndex unparsed_statement(bool *ended);
    NodeIndex labeled_statement();
    NodeIndex expression_statement();
    NodeIndex compound_statement();
    NodeIndex selection_statement();
    NodeIndex iteration_statement();
    NodeIndex jump_statement();
    /* [stmt.return.coroutine], [except.pre] */
    NodeIndex coroutine_return_statement();
    NodeIndex try_block();
    NodeIndex handler_seq();
    NodeIndex handler();
    NodeIndex exception_declaration();
    /* declaration-statement: block-declaration */
    NodeIndex block_declaration();
    /* the alternatives every declaration context shares, chosen by their
       first tokens: alias-declaration, using-enum-declaration,
       using-declaration, static_assert-declaration and
       opaque-enum-declaration; false, *n untouched, if none starts here */
    bool shared_declaration_alternative(NodeIndex *n);
    NodeIndex init_statement();
    /* condition, followed by closing (')', or ';' in a for statement) */
    NodeIndex condition(PreprocessingOpOrPunc closing);
    NodeIndex for_range_declaration();
    /* a substatement: in a block scope of its own ([basic.scope.block]/1) */
    NodeIndex substatement();

    /* ---- [stmt.ambig] */
    /* what a statement (or init-statement, or condition) that starts at
       tokens[ahead] can be, by its first tokens */
    enum class Reading : uint8_t {
        /* nothing but a declaration starts so */
        Declaration,
        /* nothing but an expression */
        Expression,
        /* a type-name or a type's keyword: either, a declaration if it can
           be ([stmt.ambig]/1, [stmt.pre]/7) */
        Either,
        /* a name the parser cannot classify: what the tokens are may
           depend on whether it is a type */
        Unknown,
    };
    Reading reading_at(unsigned ahead);
    /* the names friend declarations declare, which lookup finds nowhere */
    OwnedArray<uint32_t> friend_names;
    /* a statement f(x, y); of such a friend f and declared objects */
    bool call_of_undeclared_name(unsigned ahead);
    bool call_of_undeclared_template_id(unsigned ahead);
    bool name_alone(unsigned ahead);
    /* parse the tokens as declaration() or expression() by [stmt.ambig] */
    template <class Declaration, class Expression>
    NodeIndex declaration_or_expression(Reading r, Declaration declaration,
                                        Expression expression);
    /* how many tentative parses are open, and how many were open where the
       innermost statement or declaration that recovers began */
    unsigned speculation = 0, recovery_level = 0;
    /* a block-declaration is being parsed: a function-definition is not
       one ([dcl.fct.def.general]/2: "A function shall be defined only in
       namespace or class scope") */
    bool block_scope = false;

    /* ---- [dcl.ambig.res] */
    /* ( type-id ) at the current '(' when the tokens can be that
       ([dcl.ambig.res]/2); with cast, only when a cast-expression can
       follow.  True: the three are added.  False: nothing is, and the
       parse has failed if what the tokens are is a later step's to say. */
    /* sized_operand: of sizeof or alignof */
    bool parenthesized_type_id(bool cast, bool sized_operand = false);
    bool cast_expression_follows();

    /* ---- [expr.prim] to [expr.comma], [expr.const] */
    NodeIndex primary_expression();
    /* an id-expression of an expression; member: after . or ->, where the
       name is the object's class's to look up ([basic.lookup.classref]) */
    NodeIndex id_expression(bool member);
    bool at_plain_operand();
    NodeIndex plain_operand();
    NodeIndex postfix_expression();
    /* no_type: n is an identifier that names no type (SyntaxFact::Call) */
    NodeIndex postfix_expression_suffixes(size_t mark, TokenIndex first,
                                          NodeIndex n, bool no_type = false);
    NodeIndex expression_list();
    /* ( expression-list_opt ) at the current '(': false after
       expected(what, subclause) or another failure */
    bool parenthesized_expression_list(const char *what, const char *subclause);
    NodeIndex unary_expression();
    NodeIndex noexcept_expression();
    /* [expr.await], [expr.yield], [expr.throw] */
    NodeIndex await_expression();
    NodeIndex yield_expression();
    NodeIndex throw_expression();
    /* [expr.prim.lambda] */
    NodeIndex lambda_expression();
    NodeIndex lambda_introducer();
    NodeIndex lambda_capture();
    NodeIndex capture();
    NodeIndex lambda_declarator(ScopeIndex *parameters);
    NodeIndex new_expression();
    NodeIndex new_type_id();
    NodeIndex new_declarator();
    NodeIndex delete_expression();
    NodeIndex cast_expression();
    /* pm-expression to logical-or-expression: the operators of level
       lowest_level and above ([expr.mptr.oper] to [expr.log.or]) */
    NodeIndex binary_expression(unsigned lowest_level);
    /* *conditional: the second alternative matched */
    NodeIndex conditional_expression(Optional<bool &> conditional = {});
    NodeIndex assignment_expression();
    NodeIndex expression();
    NodeIndex constant_expression();

    /* ---- [basic.namespace], [dcl.link] */
    NodeIndex namespace_definition();
    NodeIndex namespace_alias_definition();
    NodeIndex using_directive();
    NodeIndex linkage_specification();

    /* ---- [temp], [temp.names], [temp.res], [temp.variadic] */
    /* [temp.names]/3: whether '>' and '>>' are operators.  Not in a
       template-argument-list (nor a template-parameter-list,
       [temp.param]/16) outside the brackets nested in it */
    bool greater_is_operator = true;
    /* [temp.names]/3: "the first non-nested >> is treated as two
       consecutive but distinct > tokens": the current token is the second
       of them (or the rest of a >= or >>=), split_rest */
    bool split_active = false;
    Token split_rest;
    /* [temp.res]/5: the parameter-declarations parsed now assume a
       qualified-id names a type (those of a member-declaration, of a
       declarator with a qualified declarator-id, of a lambda-declarator or
       requirement-parameter-list, of a non-type template-parameter), and
       the type-id parsed now is in a type-id-only context */
    bool parameters_implicit_typename = false;
    bool type_id_only = false;
    /* the scope a template-declaration's declaration declares its name in
       (or none); a declaration there declares a template */
    Optional<ScopeIndex> template_scope;
    /* [temp.names]/2 before C++20: the operators (by their punctuator) an
       operator function template was declared for; after another one a <
       is the operator, not a template-argument-list */
    std::array<bool, 256> operator_templates{};
    /* the kind a declaration that would declare plain declares: a
       template's ([temp.pre]/1) when it is the template-declaration's */
    NameKind declared_kind(NameKind plain);
    /* the lookahead after the '>' of the template-argument-list whose '<'
       is at tokens[ahead], brackets balanced; 0 when none ends before a
       ';', '{' or '}' */
    bool less_than_operator(unsigned i);
    Optional<bool> specialization_member_is_template(unsigned close,
                                                     uint32_t member);
    bool names_dependent(unsigned first, unsigned end);
    unsigned angle_group_end(unsigned ahead);
    unsigned angle_group_end(unsigned ahead, bool right_angles);
    /* angle_group_end of the current token, then a ( or a :: */
    bool angle_group_follows_call();
    bool angle_group_compares();
    bool angle_group_follows_call_with_arguments();
    /* the token ahead is a , ) ] } or ; (no operand continues after it) */
    bool ends_expression_at(unsigned ahead);
    /* whether the name after . or -> may be a template's, for a '<' after it */
    bool member_name_may_be_template(uint32_t name, bool qualified, bool known,
                                     ScopeIndex scope);
    bool named_pack_follows();
    bool binary_operator_follows();
    /* in the declaration of an explicit-instantiation or
       explicit-specialization ([dcl.type.elab]/1) */
    bool explicit_declaration = false;
    bool explicit_instantiation_ = false;
    /* the scope a template-declaration, explicit-specialization or
       explicit-instantiation declares its name in ([temp.pre]/5: "the
       init-declarator-list in the declaration shall contain at most one
       declarator") */
    Optional<ScopeIndex> single_declarator_scope;
    /* [temp.pre]/5: a second declarator, or one after a class template's
       definition: the failure at the current token, else false */
    bool template_declarator_violates(const DeclSpecifierFacts &specifiers,
                                      bool first);
    /* the last name of the last nested-name-specifier parsed, before its
       template-argument-list if any ([class.qual]/2) */
    uint32_t last_qualifier_name = 0;
    /* [temp.expl.spec]/1: the region of each explicit specialization of a
       class template defined so far, with the tokens of its template-id:
       an out-of-class member definition's declarator-id C<args>::m names a
       member of that class, not of the primary template ([class.mfct]/1) */
    using SpecializationRegion = SpecializationRegions::Region;
    SpecializationRegions specialization_regions;
    bool same_template_id_token(const SpecializationRegion &r, TokenIndex a,
                                TokenIndex b);
    bool same_template_id(const SpecializationRegion &r, TokenIndex b,
                          TokenIndex end);
    ScopeIndex specialization_region(ScopeIndex primary, TokenIndex id_first,
                                     TokenIndex end);
    bool same_unqualified_template_id(const SpecializationRegion &r,
                                      TokenIndex b, uint32_t length_b,
                                      TokenIndex end);
    /* a name in a class template, else in one of its explicit or partial
       specializations: what C<args>::name may name before the parser knows
       which of them the arguments select; nested: before a ::, only
       namespaces, types and templates ([basic.lookup.qual]/1) */
    NameKind lookup_qualified_or_specialization(
        ScopeIndex scope, uint32_t name, Optional<ScopeIndex &> found = {},
        Optional<bool &> dependent = {}, bool nested = false) const;
    bool abstract_pack_follows();
    /* the token ends a template-argument-list: '>', or '>>', '>=', '>>='
       of which the first '>' does ([temp.names]/3) */
    bool at_closing_angle();
    bool at_greater_as_closing_angle();
    bool accept_closing_angle();
    /* template-declaration, explicit-specialization or
       explicit-instantiation at template (or extern template); declaration
       parses the declaration they contain (a member-declaration in a
       class) */
    NodeIndex template_declaration(NodeIndex (Parser::*declaration)());
    NodeIndex explicit_instantiation(NodeIndex (Parser::*declaration)());
    NodeIndex template_head();
    NodeIndex template_parameter_list();
    NodeIndex template_parameter();
    /* a type-constraint at tokens[ahead]: nested-name-specifier_opt
       concept-name < template-argument-list_opt >_opt; *length its tokens */
    bool type_constraint_follows(unsigned ahead, unsigned *length);
    NodeIndex type_constraint();
    /* (of_lambda: after a lambda's template-parameter-list, where a
       trailing-return-type may follow) */
    NodeIndex requires_clause(bool of_lambda = false);
    /* [dcl.decl]/4: a requires-clause where none may be: `rule` reported, and
       it is read past */
    bool misplaced_requires_clause(const char *rule);
    NodeIndex constraint_logical_or_expression(bool of_lambda = false);
    NodeIndex concept_definition();
    bool deduction_guide_follows();
    NodeIndex deduction_guide();
    /* < template-argument-list_opt > at the current '<', its tokens and
       the list pending; with the name before it since mark, a node of
       kind (simple-template-id or template-id) */
    NodeIndex template_id_rest(size_t mark, TokenIndex first, SyntaxKind kind);
    NodeIndex template_argument_list();
    NodeIndex template_argument();
    /* [temp.names]/2: the identifier at the current token followed by <
       names a template: kind is what lookup found */
    bool names_template(NameKind kind, bool qualified, bool template_keyword);
    NodeIndex typename_specifier();
    /* [expr.prim.fold], [expr.prim.req], [expr.sizeof]'s sizeof ... */
    bool fold_expression_follows();
    NodeIndex fold_expression();
    NodeIndex requires_expression();
    NodeIndex requirement();

  private:
    ParserStatistics counters;
    OwnedArray<StandardKeyword> keyword_kinds;
    OwnedArray<ExtensionKeyword> extension_kinds;
};

} // namespace cplusplus

#endif
