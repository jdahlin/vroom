/*
 * labels.cpp: [stmt.label] identifier labels, [stmt.goto], and the
 * extensions of both: __label__ ([ext:gnu_local_labels]) and labels as
 * values ([ext:gnu_labels_as_values]).
 *
 *     labeled-statement:
 *         attribute-specifier-seq_opt identifier : statement
 *     jump-statement:
 *         goto identifier ;
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :context;
import :rules_statement;
import :rules_declaration;
import :rules_expression;
import :rules_initialization;

extern "C++" {

namespace cplusplus::sema2
{

/* [stmt.label]/1: "A label can be used in a goto statement before its
   declaration": the label `name` names here, made when neither its
   labeled statement nor a use of it came before */
Label StatementRules::label_named(Name name, Location at, bool address)
{
    Optional<Label> found = context.find_label(name);
    if (!found)
        found = context.make_label(name, at, false);
    if (address)
        context.take_address(*found);
    return *found;
}

/* [stmt.label]/1: "Labels shall not be redeclared within a function."  */
Analysed<Label> StatementRules::placed_label(Name name, Location at)
{
    Optional<Label> found = context.find_label(name);
    if (!found)
        found = context.make_label(name, at, false);
    if (found->scope()) {
        Failed failed = context.ill_formed(at, "stmt.label",
                                           "redefinition of label '{}'", name);
        context.note(found->where(), "previous definition is here");
        return failed;
    }
    context.place_label(*found, at);
    return *found;
}

/* [dcl.constexpr]/3: no goto statement and no identifier label before C++23
   ([ext:clang_later_edition_features]: a warning) */
void StatementRules::jumps_in_constexpr(Location at)
{
    if (context.has(LanguageFeature::NonLiteralConstexprVariables))
        return;
    auto function = constexpr_function();
    if (!function || context.jumps_reported)
        return;
    context.jumps_reported = true;
    if (function->instantiation() == Instantiation::NotBegun)
        context.extension_warning(at, "c++23-extensions",
                                  "use of this statement in a constexpr "
                                  "function is a C++23 extension");
}

/* [ext:clang_later_edition_features] C++23's [dcl.attr.assume]: a label is
   no null statement ([impl.clang]: a declaration) */
struct LabelAssumptions {
    Context &context;

    void operator()(const syntax::SyntaxAttribute &a)
    {
        auto rule = attribute_rule(context, a);
        if (rule && rule->meaning == AttributeMeaning::Assume)
            context.ill_formed(a.name, "ext:clang_later_edition_features",
                               "'assume' attribute cannot be applied to a "
                               "declaration");
    }
};

/* [stmt.label]: what a label labels.  P2324R2 (C++23): one that ends a
   compound-statement is followed by an implied null statement; before it
   that is clang's extension */
Analysed<Statement> StatementRules::labeled_by(LabeledStatement written)
{
    if (syntax::Statement labeled = written.statement())
        return statement(labeled);
    Location brace = context.location_after(written);
    if (!context.has(LanguageFeature::LabelsAnywhere))
        context.extension_warning(brace, "c++23-extensions",
                                  "label at end of compound statement is a "
                                  "C++23 extension");
    return new (context) ExpressionStatementNode(brace, none_value);
}

Analysed<Statement>
StatementRules::identifier_label(LabeledStatement written,
                                 const syntax::LabelKind &parts)
{
    if (parts.attributes) {
        if (Checked checked = attributes(context, parts.attributes,
                                         AttributeSubject::Statement);
            !checked)
            return checked.failure();
        LabelAssumptions refused{.context = context};
        syntax::each_attribute(parts.attributes, refused);
    }
    Location at = context.location(parts.identifier);
    auto label = placed_label(context.name(parts.identifier), at);
    if (!label)
        return label.failure();
    jumps_in_constexpr(at);
    auto labeled = labeled_by(written);
    if (!labeled)
        return labeled.failure();
    return new (context) LabelNode(StatementKind::Label, at, *label, *labeled);
}

/* [stmt.goto]/1: "The goto statement unconditionally transfers control to
   the statement labeled by the identifier.  The identifier shall be a
   label located in the current function." */
Analysed<Statement> StatementRules::goto_statement(syntax::Jump written)
{
    SyntaxElement identifier = syntax::goto_label(written);
    Label to = label_named(context.name(identifier),
                           context.location(identifier), false);
    return jump_to(context.location(written), to);
}

Statement StatementRules::jump_to(Location at, Label to)
{
    jumps_in_constexpr(at);
    context.pending_jumps.append({.at = at,
                                  .from = context.scope(),
                                  .before = context.next_declaration(),
                                  .to = to});
    return new (context) LabelNode(StatementKind::Goto, at, to, none_value);
}

/* [ext:gnu_labels_as_values]: goto * of a pointer, converted to
   const void * ([impl.clang]) */
Analysed<Statement> StatementRules::computed_goto(GnuComputedGoto written)
{
    /* [impl.clang]: no statement of a constexpr function (a
       lambda-expression's only when it is written constexpr: else it is none,
       [expr.prim.lambda.closure]/4) */
    if (constexpr_function())
        return context.ill_formed(written, "dcl.constexpr",
                                  "statement not allowed in constexpr "
                                  "function");
    auto target = ExpressionRules(context).expression(
        syntax::computed_goto_operand(written));
    if (!target)
        return target.failure();
    /* [impl.clang]: goto *&&label is goto label */
    if (target->kind() == ExpressionKind::LabelAddress)
        return jump_to(context.location(written), target->label());
    return jump_through(context.location(written), *target);
}

Analysed<Statement> StatementRules::jump_through(Location at, Expression target)
{
    context.pending_jumps.append({.at = at,
                                  .from = context.scope(),
                                  .before = context.next_declaration(),
                                  .to = none_value});
    if (target.is_type_dependent())
        return new (context) ComputedGotoNode(at, target);
    Type void_pointer = context.pointer_to(
        Type::fundamental(FundamentalType::Void).qualified({.const_ = true}));
    auto converted =
        InitializationRules(context, {.kind = InitializedEntity::Kind::Variable,
                                      .written = {},
                                      .place = at})
            .copy_initialize(void_pointer, target);
    if (!converted)
        return converted.failure();
    return new (context) ComputedGotoNode(at, *converted);
}

/* [ext:gnu_local_labels]: the labels of this block alone (clang takes
   the declaration anywhere in it) */
Analysed<Statement>
StatementRules::local_labels(GnuLocalLabelDeclaration written)
{
    ScratchFrame<SyntaxElement> identifiers(context.scratch);
    syntax::local_label_identifiers(written, &identifiers);
    ScratchFrame<Label> labels(context.scratch);
    for (SyntaxElement identifier : identifiers)
        labels.append(context.make_label(context.name(identifier),
                                         context.location(identifier), true));
    Location at = context.location(written);
    Statement made = new (context) ExpressionStatementNode(at, none_value);
    for (uint32_t i = labels.size(); i > 0; i--)
        made = new (context)
            LabelNode(StatementKind::LocalLabel, at, labels[i - 1], made);
    return made;
}

namespace
{

/* [stmt.dcl]/3: "A program that jumps from a point where a variable with
   automatic storage duration is not in scope to a point where it is in
   scope is ill-formed unless the variable has vacuous initialization";
   [basic.life]/1: "A variable is said to have vacuous initialization if it
   is default-initialized and, if it is of class type or a (possibly
   multi-dimensional) array thereof, that class type has a trivial default
   constructor"; clang also refuses to bypass a non-trivial destructor */
const char *bypassed(Variable v)
{
    if (v.storage_duration() != StorageDuration::Automatic)
        return "";
    /* [ext:gnu_attributes]: its function runs as the scope is left */
    if (v.symbol_attributes().cleanup)
        return "jump bypasses initialization of variable with "
               "__attribute__((cleanup))";
    Type type = v.type();
    /* (an instantiation knows it) */
    if (type.is_dependent())
        return "";
    if (auto array = type.as_array(); array && array->is_variable())
        return "jump bypasses initialization of variable length array";
    type = type.element_type();
    auto class_ = type.as_class();
    /* (default-initialized: no initializer, or a class's constructor
       called with no arguments) */
    Optional<Expression> initializer = v.initializer();
    bool vacuous = !initializer;
    if (initializer && initializer->kind() == ExpressionKind::Construct) {
        auto arguments = initializer->arguments();
        vacuous = !(arguments.begin() != arguments.end());
    }
    if (class_ && !class_->has_trivial_default_constructor())
        vacuous = false;
    if (!vacuous)
        return "jump bypasses variable initialization";
    if (class_ && class_->has_nontrivial_destructor())
        return "jump bypasses variable with a non-trivial destructor";
    return "";
}

const char *entered(ScopeEntry entry)
{
    switch (entry) {
    case ScopeEntry::Free:
        break;
    case ScopeEntry::ConstexprIf:
        return "jump enters controlled statement of constexpr if";
    case ScopeEntry::StatementExpression:
        return "jump enters a statement expression";
    case ScopeEntry::Try:
        return "jump bypasses initialization of try block";
    case ScopeEntry::Handler:
        return "jump bypasses initialization of catch block";
    }
    return "";
}

uint32_t depth_of(Scope scope)
{
    uint32_t depth = 0;
    for (Optional<Scope> s = scope; s && s->kind() == ScopeKind::Block;
         s = s->enclosing())
        depth++;
    return depth;
}

/* the innermost scope both are in */
Scope common_scope(Scope a, Scope b)
{
    uint32_t a_depth = depth_of(a);
    uint32_t b_depth = depth_of(b);
    for (; a_depth > b_depth; a_depth--)
        a = *a.enclosing();
    for (; b_depth > a_depth; b_depth--)
        b = *b.enclosing();
    while (!(a == b)) {
        a = *a.enclosing();
        b = *b.enclosing();
    }
    return a;
}

/* into `out`: what a jump past them to `label` does to the variables
   declared in `s` from `after` (none: any) up to `before` */
void collect_bypassed(Scope s, Optional<DeclarationIndex> after,
                      DeclarationIndex before, ScratchFrame<Obstacle> &out)
{
    for (Declaration d : s) {
        if (!d.index().precedes(before))
            return;
        if (after && d.index().precedes(*after))
            continue;
        if (auto v = d.as_variable())
            if (const char *what = bypassed(*v); *what)
                out.append(
                    {.at = v->where(),
                     .what = what,
                     .initialization = !v->symbol_attributes().cleanup &&
                                       !v->type().is_variably_modified()});
    }
}

/* ... and what entering `to` from `outer`, a scope around it, does */
void collect_entered(Scope to, Scope outer, DeclarationIndex before,
                     Location label, ScratchFrame<Obstacle> &out)
{
    for (Scope s = to; !(s == outer); s = *s.enclosing()) {
        collect_bypassed(s, none_value, before, out);
        if (const char *what = entered(s.entry()); *what)
            out.append({.at = label, .what = what});
    }
}

/* ... into `out`: the variables of `s` declared before `before` (after
   `after`: of those, none) that leaving them would destroy */
void collect_destroyed(Scope s, Optional<DeclarationIndex> after,
                       DeclarationIndex before, ScratchFrame<Obstacle> &out)
{
    for (Declaration d : s) {
        if (!d.index().precedes(before))
            return;
        if (after && d.index().precedes(*after))
            continue;
        auto v = d.as_variable();
        if (!v || v->storage_duration() != StorageDuration::Automatic)
            continue;
        if (v->symbol_attributes().cleanup)
            out.append({.at = v->where(),
                        .what = "jump exits scope of variable with "
                                "__attribute__((cleanup))"});
        if (v->type().is_destroyed_nontrivially())
            out.append({.at = v->where(),
                        .what = "jump exits scope of variable with "
                                "non-trivial destructor"});
    }
}

} // namespace

/* [ext:gnu_labels_as_values], [impl.clang]: destructors are not run, and a
   try block or handler is not left: a computed goto out of `from`, into
   `outer`, leaves neither */
void collect_left(Scope from, Scope outer, DeclarationIndex before,
                  Location label, ScratchFrame<Obstacle> &out)
{
    for (Scope s = from; !(s == outer); s = *s.enclosing()) {
        collect_destroyed(s, none_value, before, out);
        if (s.entry() == ScopeEntry::Try)
            out.append({.at = label, .what = "jump exits try block"});
        if (s.entry() == ScopeEntry::Handler)
            out.append({.at = label, .what = "jump exits catch block"});
    }
}

/* [stmt.dcl]/3: the switch's jump to the case label at `written`, past the
   variables declared so far in the scopes the label is in, inside the
   switch's body (a block that ended took its variables with it) */
Checked StatementRules::jump_into_scope(Location written)
{
    ScratchFrame<Obstacle> obstacles(context.scratch);
    collect_entered(context.scope(), *context.nesting.switch_outer,
                    context.next_declaration(), written, obstacles);
    if (obstacles.empty())
        return done;
    Failed failed = context.ill_formed(
        written, "stmt.dcl",
        "cannot jump from switch statement to this case label");
    for (Obstacle o : obstacles)
        context.note(o.at, "{}", o.what);
    return failed;
}

/* a jump of the function to its label `to` */
Checked StatementRules::jump_allowed(const Context::PendingJump &jump, Label to)
{
    /* (its labeled statement was ill-formed) */
    if (!to.scope())
        return done;
    Scope target = *to.scope();
    Scope common = common_scope(jump.from, target);
    ScratchFrame<Obstacle> obstacles(context.scratch);
    collect_entered(target, common, to.declared_before(), to.where(),
                    obstacles);
    if (jump.before.precedes(to.declared_before()))
        collect_bypassed(common, jump.before, to.declared_before(), obstacles);
    bool indirect = !jump.to || jump.assembly;
    if (indirect)
        collect_left(jump.from, common, jump.before, to.where(), obstacles);
    /* (back to a label: what was declared after it is destroyed) */
    if (indirect && to.declared_before().precedes(jump.before))
        collect_destroyed(common, to.declared_before(), jump.before, obstacles);
    if (obstacles.empty())
        return done;
    /* [ext:microsoft_goto]: Microsoft's modes allow one past an
       initialization, into no block a jump may not enter */
    bool allowed = context.microsoft_compatible() && !indirect;
    for (Obstacle o : obstacles)
        allowed = allowed && o.initialization;
    if (allowed) {
        context.extension_warning(jump.at, "microsoft-goto",
                                  "jump from this goto statement to its label "
                                  "is a Microsoft extension");
        for (Obstacle o : obstacles)
            context.note(o.at, "{}", o.what);
        return done;
    }
    const char *message = "cannot jump from this goto statement to its label";
    if (jump.assembly)
        message = "cannot jump from this asm goto statement to one of its "
                  "possible targets";
    else if (indirect)
        message = "cannot jump from this indirect goto statement to one of "
                  "its possible targets";
    Failed failed = context.ill_formed(jump.at, "stmt.dcl", "{}", message);
    if (jump.assembly)
        context.note(to.where(), "possible target of asm goto statement");
    else if (indirect)
        context.note(to.where(), "possible target of indirect goto statement");
    for (Obstacle o : obstacles)
        context.note(o.at, "{}", o.what);
    return failed;
}

/* the function's body is read: its labels are met, or never are, and each
   of its jumps is allowed */
Checked StatementRules::check_jumps(bool complete)
{
    Optional<Failed> failed;
    for (uint32_t i = context.first_label; i < context.function_labels.size();
         i++) {
        Label label = context.function_labels[i];
        if (!label.scope() && complete)
            failed = context.ill_formed(label.where(), "stmt.goto",
                                        "use of undeclared label '{}'",
                                        label.name());
    }
    if (failed)
        return *failed;
    for (uint32_t i = context.first_jump; i < context.pending_jumps.size();
         i++) {
        Context::PendingJump jump = context.pending_jumps[i];
        if (jump.to) {
            if (Checked checked = jump_allowed(jump, *jump.to); !checked)
                failed = checked.failure();
            continue;
        }
        /* (any label whose address is taken may be where it goes) */
        for (uint32_t l = context.first_label;
             l < context.function_labels.size(); l++) {
            Label label = context.function_labels[l];
            if (!label.address_taken())
                continue;
            if (Checked checked = jump_allowed(jump, label); !checked)
                failed = checked.failure();
        }
    }
    if (failed)
        return *failed;
    return done;
}

} // namespace cplusplus::sema2

} // extern "C++"
