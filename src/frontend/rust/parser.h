/*
 * parser.h: the recursive descent parser of one source text
 * (reference.items, .statements, .expressions, .patterns, .types), in
 * parse-items.cpp, parse-expressions.cpp and parse-types.cpp.
 *
 * The first syntax error ends the parse: fail() reports it and goes to the
 * last token, End, at which every loop here stops.  So each function returns
 * a node, never null, and its caller need not ask.
 */
#ifndef VCC_FRONTEND_RUST_PARSER_H
#define VCC_FRONTEND_RUST_PARSER_H

#include "unit.h"

namespace rust
{

struct Attributes {
    uint32_t derives = 0;
    bool keeps_name = false;
    /* #[cfg(...)] that does not hold, #[test]: the item is not there */
    bool is_left_out = false;
    /* #[path = "..."] */
    List<uint8_t> path;
    bool is_c = false; /* repr(C) */
};

class Parser
{
  public:
    /* the text is all of `into`'s.  includer: the parser of the file whose
       `mod` this one is, or null */
    Parser(Unit &crate_unit, uint32_t source_number, Module *into,
           const Parser *includer);
    /* the file's items */
    void file();
    /* where the files of its modules are: the directory of the file, ended by
       a slash, and the one for its own modules', which a file m.rs has in m/
       (reference.items.mod.outlined) */
    const char *beside = "", *inside = "";

  private:
    /* ---- tokens ---- */
    bool at(TokenKind kind) const
    {
        return current.kind == kind;
    }
    const Token &ahead(uint32_t n) const;
    void advance();
    bool take(TokenKind kind);
    void expect(TokenKind kind);
    /* the first half of `>>`, `&&`, `||`, `>=` taken as one token */
    void split(TokenKind rest);
    bool take_greater();
    void fail(const char *wanted);
    void unsupported(const char *what);
    Name identifier();
    bool at_word(const char *word) const;

    /* ---- items ---- */
    Attributes attributes();
    void attribute(Attributes &given);
    void derive_list(Attributes &given);
    void inner_attributes(Attributes &given);
    bool configuration();
    void skip_attribute_arguments();
    void item(const Attributes &given);
    void skip_item();
    bool at_item() const;
    Visibility visibility();
    Module *ancestor();
    void module(Visibility visible, const Attributes &given);
    void file_module(Module *m, const Attributes &given);
    void external_crate(Visibility visible);
    Function *function(bool in_block);
    void function_parameters(Function *f);
    void self_parameter(OwnedArray<Parameter> &out);
    void structure(Visibility visible, const Attributes &given);
    void enumeration(Visibility visible, const Attributes &given);
    void variant_fields(Variant &v);
    void constant(Visibility visible, const Attributes &given);
    Alias *alias(bool declared_only, Visibility visible);
    void use_declaration(Visibility visible);
    void use_tree(Visibility visible, bool is_global,
                  OwnedArray<PathSegment> &prefix);
    void trait(Visibility visible);
    void implementation();
    void external_block();
    List<Generic> generics();
    void bounds(List<Path *> &out);
    void where_clause(List<Generic> &of);

    /* ---- types and patterns ---- */
    TypeSyntax *type();
    Path *path(bool in_expression);
    PathSegment segment(bool in_expression);
    void generic_arguments(PathSegment &s);
    Pattern *pattern();
    Pattern *pattern_alternative();
    Pattern *pattern_path();
    Pattern *pattern_literal();
    void range_end(Pattern *p);
    bool at_pattern_literal() const;
    void field_patterns(Pattern *p, TokenKind end);

    /* ---- expressions ---- */
    Expression *make(Expression::Kind kind, Location where);
    Expression *expression();
    /* no `Name { }`: a condition's, a scrutinee's */
    Expression *expression_before_block();
    Expression *binary(uint32_t least);
    Expression *unary();
    Expression *postfix(Expression *e);
    Expression *primary();
    Expression *path_expression();
    Expression *struct_literal(Path *of);
    Expression *parenthesized();
    Expression *array();
    Expression *if_expression();
    Expression *condition();
    Expression *loop_expression(Name label);
    Expression *match_expression();
    Expression *block_expression();
    Expression *jump();
    Expression *macro_call(Path *name);
    Expression *format_arguments(Expression *call);
    Expression *panic_with(Expression *call, const char *text);
    Block *block();
    void statement(OwnedArray<Statement> &out, Expression *&tail);
    void expression_statement(OwnedArray<Statement> &out, Expression *&tail);
    void let_statement(OwnedArray<Statement> &out);

    Unit &unit;
    const uint32_t source;
    /* the module or block the current token is in */
    Module *scope;
    const Parser *const outer;
    /* `mod m { }` around the current token */
    uint32_t inline_modules = 0;
    OwnedArray<Token> tokens;
    Token current;
    uint32_t position = 0;
    bool failed = false;
    bool no_struct = false;
    static constexpr uint32_t deepest_nesting = 400;
    uint32_t depth = 0;
};

/* a format string's pieces (alloc::fmt), its arguments' names added to
   `arguments` as paths where `{name}` is none of `names` */
List<FormatPiece> parse_format(Unit &unit, Module *scope, const Token &string,
                               const OwnedArray<Name> &names,
                               OwnedArray<Expression *> &arguments);

} // namespace rust
#endif
