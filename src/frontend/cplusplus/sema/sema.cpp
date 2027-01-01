/*
 * sema.cpp: sema's entry point (sema.h): a translation unit analysed
 * by the rules (rules/) once parsed, then, when well-formed, lowered
 * (lower/).  The
 * only file that names both.
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "frontend/spelling.h"

module cplusplus;

import :internal;
import :context;
import :sema;
import :lower;
import :rules_class;
import :rules_basic;
import :rules_expression;
import :rules_template;

extern "C++" {

namespace cplusplus::sema
{

/* OPTIMIZATION: the members of a class template's specialization that wait
   for a lookup, declared by the rules */
class DeclaredWhenNamed final : public PendingMembers
{
  public:
    explicit DeclaredWhenNamed(Context &context) : context(context)
    {
    }
    void declare(ScopeIndex members, Name name) override
    {
        auto of = context.scope_at(members).owner();
        if (of && (*of).as_class())
            TemplateRules(context).declare_waiting(*(*of).as_class(), name);
    }

  private:
    Context &context;
};

struct Analysis::State {
    State(const Parser &parser, DiagnosticSink &sink, Options options)
        : parser(parser), options(options), context(parser.tokens, sink),
          names(context), waiting(context)
    {
        context.shown = names;
        context.declares_waiting(waiting);
        context.describes_types = options.describes_types;
    }
    const Parser &parser;
    Options options;
    Context context;
    DefaultsLeftOut names;
    DeclaredWhenNamed waiting;
    /* the translation unit's first declarations, analysed before the rest
       was parsed (leading_declarations) */
    uint32_t leading = 0;
    /* a definition made with them (leading_declarations) was ill-formed */
    bool early_errors = false;
    bool early_ones_stale = false;
    /* a #pragma weak or redefine_extname whose entity they do not declare: a
       unit that does not include the pragma may declare that */
    bool names_waiting = false;
    /* what one of them asked for that had no definition: one that the
       translation unit defines may give another answer */
    OwnedArray<DeclarationIndex> undefined_early;
    /* what the context has the rules do.  (Members, not static functions:
       GCC 14 fails internally on those, where a module's inline functions
       are.) */
    static Checked define_function(Context &context, Function function);
    static bool is_trivially_copyable(Context &context, Class c);
    static Checked define_initializer(Context &context, Variable variable);
};

/* Context::define_function */
Checked Analysis::State::define_function(Context &context, Function function)
{
    return TemplateRules(context).define(function);
}

/* Context::is_trivially_copyable */
bool Analysis::State::is_trivially_copyable(Context &context, Class c)
{
    return SpecialMemberRules(context).is_trivially_copyable(c);
}

/* Context::define_initializer */
Checked Analysis::State::define_initializer(Context &context, Variable variable)
{
    return TemplateRules(context).define(variable);
}

Analysis::Analysis(const Parser &parser, DiagnosticSink &sink, Options options)
    : state(parser, sink, options)
{
    Context &context = (*state).context;
    context.spelling_limit = frontend::SpellingLimit(options.spelling_limit);
    context.define_function = State::define_function;
    context.define_initializer = State::define_initializer;
    context.is_trivially_copyable = State::is_trivially_copyable;
}

Analysis::~Analysis() = default;

/* [abi:non-trivial-parameters]: the lowering asks how each class is passed.
   One that was not complete where a call, definition or trait asked
   declares its copy members now, once for every path to the lowering */
static void settle_class_passing(Context &context)
{
    SpecialMemberRules special(context);
    /* (declaring one's may name another: the list grows) */
    size_t next = 0;
    while (next < context.unsettled_passing.size()) {
        Class c = context.unsettled_passing[next++];
        if (c.is_defined() && !Declaration(c).is_pattern())
            special.prepare_calls(Type::of_class(c));
    }
}

void Analysis::leading_declarations(const OwnedArray<NodeIndex> &parsed)
{
    leading_step(parsed, false);
}

void Analysis::units_ahead(const OwnedArray<NodeIndex> &parsed)
{
    leading_step(parsed, true);
}

void Analysis::leading_step(const OwnedArray<NodeIndex> &parsed, bool units)
{
    State &s = *state;
    Context &context = s.context;
    context.severities_from(s.parser.diagnostics);
    context.after_syntax_errors = s.parser.diagnostics.error_count != 0;
    /* (the parser goes on after this step: the views are this step's) */
    const SyntaxContext syntax(s.parser.tree, s.parser.tokens, s.parser);
    SyntaxScope views(syntax);
    context.leading = true;
    bool found = true;
    if (units) {
        found = analyse_units_ahead(context, parsed);
    } else {
        analyse_leading_declarations(context, parsed);
        s.leading = parsed.size();
    }
    context.leading = false;
    /* [temp.point]/7: the end of the translation unit is a point of
       instantiation of each specialization used so far; so is where it was
       used, and here, after that, they are defined once for whatever the
       translation unit goes on with.  "If two different points of
       instantiation give a template specialization different meanings
       according to the one-definition rule" the program is ill-formed, no
       diagnostic required; compilers take the end's, so leading_missed
       tells when this one may differ */
    const uint32_t errors = context.errors();
    context.early_definitions = true;
    OwnedArray<DeclarationIndex> undefined;
    context.collect_undefined(undefined);
    TemplateRules(context).define_used(false);
    context.collect_undefined(none_value);
    context.early_definitions = false;
    for (DeclarationIndex asked : undefined)
        if (!context.declaration(asked).is_defined())
            s.undefined_early.append(asked);
    context.early_end = context.next_declaration();
    s.early_errors = !found || context.errors() != errors;
    s.names_waiting =
        context.watch() &&
        (!context.symbol_pragmas_waiting.empty() ||
         context.symbol_pragmas_read < context.symbol_pragma_count());
}

void Analysis::watched_by(PrefixWatch &watch, bool hides_symbols)
{
    (*state).context.watched_by(watch, hides_symbols);
}

void Analysis::unit_begins(uint32_t token)
{
    Context &context = (*state).context;
    context.leading_early = static_cast<uint32_t>(context.named_early.end() -
                                                  context.named_early.begin());
    context.leading_used = context.used_instantiations.size();
    context.leading_used_variables = context.used_variables.size();
    (*context.watch())
        .unit_begins(context.watched_text, context.next_declaration().hashed(),
                     token);
}

bool Analysis::leading_missed() const
{
    const State &s = *state;
    return s.early_errors || s.early_ones_stale || s.names_waiting;
}

void Analysis::translation_unit(Optional<SyntaxRelease &> release)
{
    State &s = *state;
    Context &context = s.context;
    context.syntax_release = release;
    context.severities_from(s.parser.diagnostics);
    context.after_syntax_errors = s.parser.diagnostics.error_count != 0;
    /* the views read the tree as it is now: its arrays must not move while
       this step runs */
    const SyntaxContext syntax(s.parser.tree, s.parser.tokens, s.parser);
    SyntaxScope views(syntax);
    Measurement analysis(s.options.statistics);
    context.translation_unit = SyntaxRef(s.parser.tree.root);
    analyse_translation_unit(
        context, syntax::TranslationUnit(context.translation_unit), s.leading);
    end_of_translation_unit(context);
    s.early_ones_stale = ArgumentDependentLookup::early_ones_stale(context);
    context.hidings_settled();
    context.paths_settled();
    for (DeclarationIndex asked : s.undefined_early)
        s.early_ones_stale =
            s.early_ones_stale || context.declaration(asked).is_defined();
    for (TokenIndex unread : s.parser.unread_attributes)
        context.ill_formed(SyntaxElement::from_token(unread),
                           "ext:gnu_attributes",
                           "'clang::unsafe_buffer_usage' attribute takes no "
                           "arguments");
    LambdaEscapes(context).unit();
    analysis.stop();
    if (s.options.statistics)
        context.print_statistics(s.options.errfd, analysis);
}

void Analysis::lower(cc::Unit &unit, const char *main_path)
{
    State &s = *state;
    Context &context = s.context;
    const SyntaxContext syntax(s.parser.tree, s.parser.tokens, s.parser);
    SyntaxScope views(syntax);
    context.lowering_begins();
    settle_class_passing(context);
    BackEnd back_end(unit);
    Lowering lowering(context, back_end);
    lowering.translation_unit(main_path);
    context.paths_settled();
    if (s.options.statistics)
        dprintf(s.options.errfd, "analysis-statistics: constant-visits\t%llu\n",
                static_cast<unsigned long long>(lowering.constant_visits()));
}

uint32_t Analysis::errors() const
{
    return (*state).context.errors();
}

uint32_t Analysis::refusals() const
{
    return (*state).context.refusals();
}

void Analysis::write_claims(Claims wanted, common::Buffer *out)
{
    Context &context = (*state).context;
    if (wanted.declarations) {
        common::buffer_string_append(out, "#cxx-dump declaration-claims\n");
        context.write_declaration_claims(out);
    }
    if (wanted.lookups) {
        common::buffer_string_append(out, "#cxx-dump lookup-claims\n");
        context.write_lookup_claims(out);
        common::buffer_string_append(out, "#cxx-dump declared-places\n");
        context.write_declared_places(out);
    }
    if (wanted.layouts) {
        common::buffer_string_append(out, "#cxx-dump layout-claims\n");
        context.write_layout_claims(out);
    }
}

} // namespace cplusplus::sema

} // extern "C++"
