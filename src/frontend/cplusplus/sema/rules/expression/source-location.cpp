/*
 * source-location.cpp: [ext:clang_source_location] (clang Language
 * Extensions, Source location builtins): __builtin_source_location(), the
 * primitive of std::source_location::current ([support.srcloc.cons]/1), and
 * __builtin_FILE(), __builtin_FILE_NAME(), __builtin_FUNCTION(),
 * __builtin_LINE() and __builtin_COLUMN(), the values it is made of.
 *
 * A value names the place the builtin is written at, but in a default
 * argument ([dcl.fct.default]/5, "evaluated each time the function is
 * called") the call's, and in a default member initializer the
 * constructor's; of nested ones the outermost's.  The rules alone decide:
 * each value is an ordinary expression (a literal, a string, the address of
 * a static object), and a use of an expression holding one makes it again
 * for that use's place, so constant evaluation and lowering see nothing
 * new.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <utility>

module cplusplus;

import :internal;
import :rules_basic;
import :rules_expression;
import :context;
import :rules_initialization;
import :rules_template;

extern "C++" {

namespace cplusplus::sema
{

Optional<DeclarationIndex> SourceLocationRules::function_here() const
{
    if (auto function = context.enclosing_function())
        return function->index();
    return none_value;
}

Analysed<Expression>
SourceLocationRules::written(ClangSourceLocationExpression e)
{
    SyntaxElement builtin = syntax::location_builtin(e);
    Location at = context.location(e);
    static constexpr std::array<std::pair<const char *, SourceLocationKind>, 7>
        builtins = {
            {{"__builtin_FILE", SourceLocationKind::File},
             {"__builtin_FILE_NAME", SourceLocationKind::FileName},
             {"__builtin_FUNCTION", SourceLocationKind::Function},
             {"__builtin_FUNCSIG", SourceLocationKind::Signature},
             {"__builtin_LINE", SourceLocationKind::Line},
             {"__builtin_COLUMN", SourceLocationKind::Column},
             {"__builtin_source_location", SourceLocationKind::Object}}};
    auto in = function_here();
    for (auto [name, which] : builtins)
        if (context.spells(builtin, name))
            return make(which, at, at, in);
    return context.not_yet(e, "ext:clang_source_location",
                           "this source location builtin");
}

Analysed<Expression> SourceLocationRules::predefined(SourceLocationKind which,
                                                     SyntaxElement token)
{
    Location at = context.location(token);
    auto in = function_here();
    return make(which, at, at, in);
}

Optional<SourceLocationUse>
SourceLocationRules::use_of(ExpressionIndex node) const
{
    /* (in the order of their nodes, which are only appended) */
    const SourceLocationUse *uses = context.source_location_uses.begin();
    size_t low = 0;
    size_t high = context.source_location_uses.size();
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (uses[middle].node.position() < node.position())
            low = middle + 1;
        else
            high = middle;
    }
    if (low == context.source_location_uses.size() ||
        uses[low].node.position() != node.position())
        return none_value;
    return uses[low];
}

bool SourceLocationRules::names_place(Expression e) const
{
    if (context.source_location_uses.empty())
        return false;
    if (use_of(e.index()))
        return true;
    if (e.kind() == ExpressionKind::Constant)
        return names_place(e.operand());
    /* (a closure's body is a function of its own) */
    bool named = false;
    for (Expression operand : e.operands())
        named = named || names_place(operand);
    return named;
}

Analysed<Expression> SourceLocationRules::used_at(Expression e, Location at)
{
    if (!names_place(e))
        return e;
    auto in = function_here();
    return rebound(e, at, in);
}

Analysed<Expression> SourceLocationRules::used_at_closing_brace(Expression e,
                                                                Location open)
{
    /* OPTIMIZATION: the brace is looked for only if something names its place:
       each omitted element of an array asks */
    if (!names_place(e))
        return e;
    return used_at(e, context.closing_brace(open));
}

Analysed<Expression> SourceLocationRules::rebound(Expression e, Location at,
                                                  Optional<DeclarationIndex> in)
{
    if (auto use = use_of(e.index())) {
        /* (a predefined name is that of where it is written) */
        if (use->which >= SourceLocationKind::Func)
            return e;
        return make(use->which, use->written, at, in);
    }
    /* an immediate invocation: made of the call again, its value this
       place's */
    if (e.kind() == ExpressionKind::Constant)
        return rebound(e.operand(), at, in);
    if (e.kind() == ExpressionKind::StatementExpression)
        return context.not_yet(e.where(), "ext:clang_source_location",
                               "a source location builtin with a statement "
                               "expression in a default argument");
    ScratchFrame<Expression> operands(context.scratch);
    bool changed = false;
    for (Expression operand : e.operands()) {
        if (!names_place(operand)) {
            operands.append(operand);
            continue;
        }
        auto made = rebound(operand, at, in);
        if (!made)
            return made.failure();
        changed = changed || !(*made == operand);
        operands.append(*made);
    }
    if (!changed)
        return e;
    Expression made =
        context.rebuilt(e, operands.span(), e.type(), e.declaration());
    Optional<Function> called;
    if (made.is_call() && made.kind() != ExpressionKind::IndirectCall)
        called = made.called();
    else if (made.kind() == ExpressionKind::Construct)
        called = made.declaration()->as_function();
    if (called && called->constexpr_kind() == ConstexprKind::Consteval)
        return ConstantExpressionRules(context).immediate(made.where(), made,
                                                          *called);
    return made;
}

/* whether what `written` is the function around is made in `made`: none, or
   a lambda's call operator that is no instance of it */
bool SourceLocationRules::signature_of(Optional<DeclarationIndex> written,
                                       Optional<DeclarationIndex> made) const
{
    if (!made)
        return true;
    auto f = context.declaration(*made).as_function();
    if (!f)
        return false;
    auto closure = f->member_of();
    if (!closure || !closure->is_closure())
        return false;
    auto around = context.declaration(*written).as_function();
    auto of = around->member_of();
    return !of || !of->is_closure();
}

Analysed<Optional<Expression>>
SourceLocationRules::substituted(Expression pattern)
{
    if (context.source_location_uses.empty())
        return Optional<Expression>();
    auto use = use_of(pattern.index());
    if (!use)
        return Optional<Expression>();
    auto in = function_here();
    /* (a lambda's signature is made in no function, or its call operator:
       in the one the lambda is in) */
    if (use->in && signature_of(use->in, in))
        for (Optional<Scope> s = context.scope(); s; s = s->enclosing())
            if (auto function = s->function();
                function && !signature_of(use->in, function->index())) {
                in = function->index();
                break;
            }
    if (in == use->in)
        return Optional<Expression>(pattern);
    auto made = make(use->which, use->written, use->at, in);
    if (!made)
        return made.failure();
    return Optional<Expression>(*made);
}

/* a pointer to `pointee` in a template's pattern: the value is each
   specialization's, made again by it */
static Expression instantiated_value(Context &context, Location written,
                                     Type pointee)
{
    std::array<Expression, 1> none{Expression(new (context) LiteralExpression(
        written, Type::fundamental(FundamentalType::UnsignedInt), uint64_t{0},
        LiteralCategory::Integer))};
    return new (context) DependentOperationNode(
        written, DependentForm::Initialize, 0, {none.data(), none.size()},
        context.pointer_to(pointee));
}

/* the value of the builtin written at `written` that names the place `at`,
   in the function `in` */
Analysed<Expression> SourceLocationRules::make(SourceLocationKind which,
                                               Location written, Location at,
                                               Optional<DeclarationIndex> in)
{
    const SourceLocation place = context.invocation_end(at);
    SourcePosition p = context.position(place);
    Analysed<Expression> made = Failed{Failure::Diagnosed};
    switch (which) {
    case SourceLocationKind::Line:
    case SourceLocationKind::Column: {
        uint32_t value = p.line;
        if (which == SourceLocationKind::Column)
            value = p.column;
        made = Expression(new (context) LiteralExpression(
            written, Type::fundamental(FundamentalType::UnsignedInt),
            uint64_t{value}, LiteralCategory::Integer));
        break;
    }
    case SourceLocationKind::File:
    case SourceLocationKind::FileName: {
        const char *name = p.file_name;
        if (which == SourceLocationKind::FileName)
            if (const char *slash = strrchr(name, '/'))
                name = slash + 1;
        made = string(written, name, strlen(name));
        if (made)
            context.names_path(made->operand(), place);
        break;
    }
    case SourceLocationKind::Function: {
        DiagnosticText name;
        if (in)
            append_function_name(context, name, context.declaration(*in));
        made = string(written, name.text(), name.size());
        break;
    }
    case SourceLocationKind::Object:
        made = object(written, place, in);
        break;
    case SourceLocationKind::Signature: {
        DiagnosticText name;
        /* (a template's pattern: made again by its specializations) */
        Optional<Function> f;
        if (in)
            f = context.declaration(*in).as_function();
        if (f && f->is_templated()) {
            made = instantiated_value(context, written,
                                      Type::fundamental(FundamentalType::Char)
                                          .qualified({.const_ = true}));
            break;
        }
        if (in && !append_pretty_function_name(
                      context, name, context.declaration(*in),
                      FunctionSpelling::MicrosoftSignature))
            return context.not_yet(written, "ext:clang_source_location",
                                   "the name of this function");
        made = string(written, name.text(), name.size());
        break;
    }
    case SourceLocationKind::Func:
    case SourceLocationKind::PrettyFunction:
    case SourceLocationKind::MicrosoftSignature:
    case SourceLocationKind::MicrosoftFunction:
        made = named_array(which, written, in);
        break;
    }
    if (!made)
        return made;
    context.source_location_uses.append({.node = made->index(),
                                         .which = which,
                                         .written = written,
                                         .at = at,
                                         .in = in});
    return made;
}

/* the array a predefined name is in the function `in`: outside a function
   __func__ is empty and __PRETTY_FUNCTION__ "top level" ([impl.clang]).
   The signature of a template's pattern differs from its
   specializations': its array's bound is value-dependent */
Analysed<Expression>
SourceLocationRules::named_array(SourceLocationKind which, Location written,
                                 Optional<DeclarationIndex> in)
{
    DiagnosticText name;
    bool pattern = false;
    if (which == SourceLocationKind::Func) {
        if (in)
            append_function_name(context, name, context.declaration(*in));
    } else if (!in) {
        if (which == SourceLocationKind::PrettyFunction)
            name.append("top level");
    } else {
        Declaration function = context.declaration(*in);
        auto f = function.as_function();
        FunctionSpelling spelling = FunctionSpelling::Pretty;
        if (which == SourceLocationKind::MicrosoftSignature)
            spelling = FunctionSpelling::MicrosoftSignature;
        if (which == SourceLocationKind::MicrosoftFunction)
            spelling = FunctionSpelling::MicrosoftQualified;
        pattern = f && f->is_templated();
        if (!pattern &&
            !append_pretty_function_name(context, name, function, spelling))
            return context.not_yet(written, "ext:clang_predefined_names",
                                   "the name of this function");
    }
    Expression literal =
        made_string_literal(context, written, name.text(), name.size());
    if (!pattern)
        return literal;
    StringUnits units = literal.string_units();
    Type size = Type::fundamental(context.size_type());
    std::array<Expression, 1> length{Expression(new (context) LiteralExpression(
        written, size, uint64_t{units.count + 1}, LiteralCategory::Integer))};
    Expression bound = new (context)
        DependentOperationNode(written, DependentForm::Initialize, 0,
                               {length.data(), length.size()}, size);
    return Expression(new (context) StringLiteralExpression(
        written,
        context.dependent_array_of(literal.type().as_array()->element(), bound),
        units));
}

Expression made_string_literal(Context &context, Location at, const char *text,
                               size_t length)
{
    StringUnits units = context.synthesized_units(text, length);
    Type element =
        Type::fundamental(FundamentalType::Char).qualified({.const_ = true});
    return new (context) StringLiteralExpression(
        at, context.array_of(element, Optional<uint64_t>(units.count + 1)),
        units);
}

/* a string of `length` characters, as a string-literal's value */
Analysed<Expression>
SourceLocationRules::string(Location written, const char *text, size_t length)
{
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Argument,
                  .written = SyntaxElement(),
                  .place = written});
    return initialization.pointer_value(
        made_string_literal(context, written, text, length));
}

/* the members __builtin_source_location gives values to, and no other */
static bool holds_location(Context &context, Class implementation)
{
    Type text = context.pointer_to(
        Type::fundamental(FundamentalType::Char).qualified({.const_ = true}));
    uint32_t members = 0;
    for (Declaration d : implementation.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        members++;
        Name name = member->name();
        if (name == context.name_of("_M_file_name") ||
            name == context.name_of("_M_function_name")) {
            if (!(member->type() == text))
                return false;
        } else if (name == context.name_of("_M_line") ||
                   name == context.name_of("_M_column")) {
            if (!member->type().is_integral())
                return false;
        } else {
            return false;
        }
    }
    return members == 4 && implementation.is_standard_layout();
}

/* std::source_location::__impl, which clang asks to be defined before */
Analysed<Class> SourceLocationRules::implementation_class(Location written)
{
    ReachableNames reachable(context);
    Optional<Class> found;
    Optional<Namespace> std_;
    if (auto named = context.global_scope().find(context.name_of("std")))
        std_ = named->as_namespace();
    /* ([namespace.qual]/1: through an inline namespace, libc++'s std::__1) */
    if (std_) {
        auto outer = QualifiedNameRules(context).lookup(
            QualifiedRegion::of_namespace(*std_),
            context.name_of("source_location"), SyntaxElement());
        if (!outer)
            return outer.failure();
        if (outer->first() && outer->first()->as_class()) {
            auto inner = context
                             .lookup_in(outer->first()->as_class()->members(),
                                        context.name_of("__impl"))
                             .first();
            if (inner)
                found = inner->as_class();
        }
    }
    if (!found || !found->is_defined())
        return context.ill_formed(
            written, "ext.clang",
            "'std::source_location::__impl' must be defined before "
            "'__builtin_source_location' is called");
    if (!holds_location(context, *found))
        return context.ill_formed(
            written, "ext:clang_source_location",
            "'std::source_location::__impl' must be standard-layout and have "
            "only two 'const char *' fields '_M_file_name' and "
            "'_M_function_name', and two integral fields '_M_line' and "
            "'_M_column'");
    return *found;
}

/* [ext:clang_source_location]: "a pointer to a global object holding the
   file name, function name, line and column", a static object of its own,
   of which constant evaluation keeps the value */
Analysed<Expression> SourceLocationRules::object(Location written,
                                                 SourceLocation place,
                                                 Optional<DeclarationIndex> in)
{
    auto implementation = implementation_class(written);
    if (!implementation)
        return implementation.failure();
    /* (a template's pattern: the value is each specialization's, made
       again by it) */
    if (in) {
        auto f = context.declaration(*in).as_function();
        if (f && f->is_templated())
            return instantiated_value(
                context, written,
                Type::of_class(*implementation).qualified({.const_ = true}));
    }
    DiagnosticText function;
    if (in && (!append_pretty_function_name(context, function,
                                            context.declaration(*in)) ||
               function.truncated()))
        return context.not_yet(written, "ext:clang_source_location",
                               "the name of this function");
    const SourcePosition position = context.position(place);
    auto file = string(written, position.file_name, strlen(position.file_name));
    if (!file)
        return file.failure();
    context.names_path(file->operand(), place);
    auto named = string(written, function.text(), function.size());
    if (!named)
        return named.failure();
    Type type = Type::of_class(*implementation).qualified({.const_ = true});
    ScratchFrame<Evaluator::MemberValue> values(context.scratch);
    Evaluator evaluator(context, EvaluationPurpose::Language);
    for (Declaration d : implementation->members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Evaluator::MemberValue value{.member = *member};
        if (member->name() == context.name_of("_M_file_name"))
            value.string = file->operand();
        else if (member->name() == context.name_of("_M_function_name"))
            value.string = named->operand();
        else if (member->name() == context.name_of("_M_line"))
            value.number = position.line;
        else if (member->name() == context.name_of("_M_column"))
            value.number = position.column;
        else
            return context.not_yet(written, "ext:clang_source_location",
                                   "this std::source_location::__impl");
        values.append(value);
    }
    EvaluationResult result =
        evaluator.static_object(written, type, values.span());
    if (result.status != EvaluationStatus::Value)
        return context.not_yet(written, "ext:clang_source_location",
                               "this std::source_location::__impl");
    auto block = static_cast<uint32_t>(result.value.low);
    context.source_location_blocks.append(block);
    return Expression(new (context) ConstantResult(
        *file, context.pointer_to(type), ValueCategory::Prvalue,
        ConstantValue::of(ConstantAddress::of_temporary(block).value())));
}

/* `member`'s initializer as `constructor` of `of` uses it (none: the
   implicit default constructor, whose place is `implicit`'s or the
   class's) */
Checked SourceLocationRules::bind(DataMember member, Class of,
                                  Optional<Function> constructor, Location at,
                                  Optional<Function> implicit)
{
    Optional<DeclarationIndex> in = of.index();
    Optional<DeclarationIndex> key;
    if (constructor) {
        in = constructor->index();
        key = in;
    } else if (implicit) {
        in = implicit->index();
    }
    auto made = rebound(*member.default_initializer(), at, in);
    if (!made)
        return made.failure();
    member.bind_initializer(context, key, *made);
    return done;
}

Checked SourceLocationRules::bind_initializer(DataMember member)
{
    if (!names_place(*member.default_initializer()))
        return done;
    Class c = *member.scope().owner()->as_class();
    while (auto object = c.anonymous_object()) {
        if (!object->as_data_member())
            break;
        c = *object->scope().owner()->as_class();
    }
    /* (a pattern's are made again by each instantiation) */
    if (c.is_pattern())
        return done;
    context.mark_initializers_name_place(c);
    /* (an immediate invocation is one here, not in the initializer) */
    Restore<Optional<Class>> no_initializer(context.within.initializer_class,
                                            Optional<Class>());
    if (c.default_constructor_is_implicit())
        if (Checked bound = bind(member, c, none_value, c.where()); !bound)
            return bound;
    for (Declaration d : c.members()) {
        auto f = d.as_function();
        if (!f || !f->is_constructor())
            continue;
        if (Checked bound = bind(member, c, *f, f->where()); !bound)
            return bound;
        /* (a default constructor defaulted on its first declaration is
           made as the implicit one is) */
        if (f->is_defaulted() && f->parameters().empty())
            if (Checked bound = bind(member, c, none_value, f->where(), *f);
                !bound)
                return bound;
    }
    return done;
}

/* the members of `inner`, the constructor's class or an anonymous union or
   struct in it */
Checked SourceLocationRules::bind_members(Class inner, Function constructor,
                                          Location at)
{
    for (Declaration d : inner.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Checked bound = done;
        if (auto anonymous = member->anonymous_class())
            bound = bind_members(*anonymous, constructor, at);
        else if (auto value = member->default_initializer();
                 value && names_place(*value))
            bound = bind(*member, *constructor.member_of(), constructor, at);
        if (!bound)
            return bound;
    }
    return done;
}

Checked SourceLocationRules::bind_construction(Declaration subobject,
                                               Class made, Class of,
                                               Optional<Function> constructor,
                                               bool implicit, Location at)
{
    auto construction = made.default_construction();
    if (!construction || of.is_pattern() || !names_place(*construction))
        return done;
    /* ([class.union.anon]/1: its members are the class's) */
    while (auto object = of.anonymous_object()) {
        if (!object->as_data_member())
            break;
        of = *object->scope().owner()->as_class();
    }
    Optional<DeclarationIndex> in = of.index();
    if (constructor)
        in = constructor->index();
    auto call = rebound(*construction, at, in);
    if (!call)
        return call.failure();
    if (auto base = subobject.as_class()) {
        if (constructor)
            of.bind_base_construction(context, *base, constructor, *call);
        if (implicit)
            of.bind_base_construction(context, *base, none_value, *call);
        return done;
    }
    DataMember member = *subobject.as_data_member();
    Expression value = *call;
    if (member.type().as_array()) {
        ScratchFrame<Expression> elements(context.scratch);
        elements.append(value);
        value = new (context) ArrayInitialization(at, member.type(), elements);
    }
    if (constructor)
        member.bind_initializer(context, constructor->index(), value);
    if (implicit)
        member.bind_initializer(context, none_value, value);
    return done;
}

Checked SourceLocationRules::bind_constructor(Function constructor, Location at)
{
    Class c = *constructor.member_of();
    if (!c.initializers_name_place())
        return done;
    return bind_members(c, constructor, at);
}

} // namespace cplusplus::sema

} // extern "C++"
