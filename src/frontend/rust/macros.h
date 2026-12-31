/*
 * macros.h: macro_rules! (reference.macros-by-example): a macro's rules, what
 * a call's tokens gave a rule's variables, and the tokens the call becomes.
 * The parser reads the rules, matches a call against them and parses what it
 * becomes (parse-macros.cpp).
 *
 * What a fragment such as $e:expr matched stands, wherever the macro writes
 * it, between an OpenGroup and a CloseGroup: it stays one expression.
 *
 * Hygiene: each token's Location says which expansion wrote it; a variable
 * or label is only what a name of the same expansion means
 * (Checker::find_local).
 */
#ifndef VCC_FRONTEND_RUST_MACROS_H
#define VCC_FRONTEND_RUST_MACROS_H

#include "unit.h"

namespace rust
{

/* reference.macros-by-example.meta */
enum class Fragment : uint8_t {
    Block,
    Expression,
    Guard, /* if a && let b = c */
    Identifier,
    Item,
    Lifetime,
    Literal,
    Meta,
    Pattern,
    PatternAlternative, /* pat_param: no `|` around it */
    Path,
    Statement,
    TokenTree,
    Type,
    Visibility,
    Count,
};

/* a rule's matcher or what it becomes, in a row: a repetition is its Repeat,
   the nodes in it and its RepeatEnd */
struct MacroNode {
    enum class Kind : uint8_t {
        Token,
        Variable,
        Repeat,
        RepeatEnd,
        Ignored,     /* ${ignore($a)}: only that its repetition is $a's */
        RoundNumber, /* ${index()} */
        RoundCount,  /* ${len()} */
        TimesCount,  /* ${count($a)} */
        Joined,      /* ${concat(a, $b)}: parts */
        JoinedText,  /* ${concat_str(a, $b)} */
    };
    Kind kind = Kind::Token;
    Fragment fragment = Fragment::TokenTree;
    /* a Repeat's: Star, Plus or Question */
    TokenKind operation = TokenKind::Star;
    bool has_separator = false;
    bool may_be_empty = false; /* a Repeat's round, of no token */
    bool is_older = false;     /* a variable of an edition before 2024 */
    /* the token, the variable's name, the separator */
    Token token;
    Location at;
    /* a variable's number; the first in a repetition, and how many are */
    uint32_t variable = 0, variables = 0;
    /* a Repeat's RepeatEnd, and back */
    uint32_t other = 0;
    /* ${index(1)}, ${len(1)}: of the repetition that many further out;
       ${count($a, 1)}: not of the innermost.  0 too if there is none */
    uint32_t level = 0;
    /* tokens and variables */
    List<MacroNode> parts;
};

struct MacroRule {
    /* `(...) =>`, `attr(...) (...) =>`, whose matcher begins with the first
       parentheses, or `derive() (...) =>` */
    using Use = MacroUse;
    Use use = Use::Call;
    Location at;
    List<MacroNode> matcher, body;
    uint32_t variables = 0;
};

struct MacroRules {
    Name name;
    Location at;
    /* the module or block it is written in */
    Module *scope = nullptr;
    /* the one defined before it that is still in scope where it is
       (reference.macros-by-example.scope.textual) */
    const MacroRules *before = nullptr;
    List<MacroRule> rules;
    List<Name> allowed; /* unstable features its text may use */
    /* its matchers' and bodies' */
    List<Token> tokens;
    const MacroRules *same_name = nullptr;
    bool is_exported = false;
    /* the macros that it calls by their names are of its own crate
       (reference.macros-by-example.hygiene.local_inner_macros) */
    bool has_local_inner = false;
    bool is_item = false; /* `macro name`, and no macro_rules! */
    uint32_t inside = 0;  /* Unit::nestings */
    /* a procedural one's, which has no rules: its number there; the names of
       the attributes that a derive's item may have */
    MacroProgram *program = nullptr;
    uint32_t number = 0;
    MacroUse use = MacroUse::Call;
    List<Name> helpers;
    bool is_quote = false; /* proc_macro's (quote.cpp) */
    /* the compiler's own, line! and others: one that stands for them where a
       `use` names them (compiler_macro()) */
    bool is_built_in = false;
    /* no macro, but the attribute that an #[eii] made */
    Implementable *implementable = nullptr;
};

/* #[macro_use] extern crate: the macros that the crate exports are known by
   their names alone where nothing else has the name
   (reference.names.preludes.macro_use) */
struct MacroCrate {
    Location at;
    const Module *crate = nullptr;
    /* #[macro_use(a, b)]: only these */
    bool has_names = false;
    List<Name> names;
    const MacroCrate *before = nullptr;
};

/* what a match went through, the last first */
struct MatchEvent {
    enum class Kind : uint8_t { Fragment, Enter, Iteration, Leave };
    Kind kind = Kind::Fragment;
    List<Token> tokens;
    const MatchEvent *before = nullptr;
};

/* while it is there, what the pool gives is given back when it goes.  What was
   matched has been written by then */
class MatchPool
{
  public:
    explicit MatchPool(Unit &of);
    ~MatchPool();
    /* ... from now on, what it gives stays */
    void end();
    MatchPool(const MatchPool &) = delete;
    MatchPool &operator=(const MatchPool &) = delete;

  private:
    Unit &unit;
    bool is_outermost;
    Pool matched;
};

inline bool opens(TokenKind kind)
{
    return kind == TokenKind::LeftParenthesis ||
           kind == TokenKind::LeftBracket || kind == TokenKind::LeftBrace ||
           kind == TokenKind::OpenGroup;
}
inline bool closes(TokenKind kind)
{
    return kind == TokenKind::RightParenthesis ||
           kind == TokenKind::RightBracket || kind == TokenKind::RightBrace ||
           kind == TokenKind::CloseGroup;
}
/* the crate of the macro that $crate is written in */
Module *crate_of(const Unit &unit, Location at);

/* parse-items.cpp: a source's tokens, by the keywords of the edition */
List<Token> tokens_of(Unit &unit, uint32_t source, const Tokenizing &how);
/* an identifier's or keyword's name, or none */
Name word_of(Unit &unit, const Token &token);
/* whether a matcher's token is the call's */
bool same_token(const Unit &unit, const Token &a, const Token &b);
/* tokens as stringify! writes them */
/* whether nothing is between a token and the one that follows it */
bool touches(const Token &a, const Token &b);
std::string_view comment_text(const Unit &unit, const Token &t);
void append_escaped(std::string_view text, OwnedArray<char> &out);
Token as_attribute(Unit &unit, const Token &t);
void append_text(const Unit &unit, const Token *tokens, uint32_t count,
                 OwnedArray<uint8_t> &out);
/* the fragment called so; false: there is none */
bool fragment_named(const Unit &unit, Name name, Fragment &found);

/* a call of `macro` at `call` that matched the rule: the tokens it becomes.
   false: they cannot be made, which is reported */
bool transcribe(Unit &unit, const MacroRules &macro, const MacroRule &rule,
                const MatchEvent *last, Location call, OwnedArray<Token> &out);

/* the macro a path names where the macros from `textual` on are in scope, or
   null (reference.macros-by-example.scope) */
const MacroRules *find_macro(const Unit &unit, const Path &path,
                             const MacroRules *textual);
/* the macro that `crate` lets others see under the name, or null */
const MacroRules *exported_macro(const Unit &unit, const Module *crate,
                                 Name name);
/* what gives the name in m, `*`s only where nothing else does */
struct MacroGiver {
    const MacroRules *macro = nullptr;
    bool is_glob = false;
    uint32_t inside = 0;
};
void macro_givers(const Unit &unit, const Module *m, Name name,
                  OwnedArray<MacroGiver> &out);
/* whether a path may name one of the language's own */
bool may_be_built_in(const Unit &unit, const Path &path);
/* the name of the compiler's own macro that a call's path is for, under
   whatever name it was imported; else none */
Name compiler_macro(const Unit &unit, const Path &path,
                    const MacroRules *textual);
/* those are the library's */
void define_built_in_macros(Unit &unit);
/* whether a `use` names a macro */
bool imports_macro(const Unit &unit, const Import &i);

} // namespace rust
#endif
