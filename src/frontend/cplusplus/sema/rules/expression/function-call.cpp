/*
 * function-call.cpp: [expr.call] Function call.
 *
 *     postfix-expression:
 *         postfix-expression ( expression-list_opt )
 */
module;

#include <algorithm>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_expression;
import :rules_basic;
import :rules_template;
import :rules_class;
import :context;
import :rules_overload;
import :rules_declaration;
import :rules_conversion;
import :rules_initialization;

extern "C++" {

namespace cplusplus::sema
{

/* [temp.dep.expr]/3: whether a template-id's arguments, a DependentName's,
   wait for the instantiation */
static bool has_dependent_arguments(const Context &context, Type named)
{
    auto arguments = named.as_dependent_name()->arguments;
    if (!arguments)
        return false;
    bool waits = false;
    for (TemplateArgument argument :
         context.specialization(*arguments).arguments())
        waits = waits || context.awaits_instantiation(argument);
    return waits;
}

/* [expr.post]: the postfix-expressions analysed so far */
Analysed<Expression>
ExpressionRules::postfix_operation(PostfixOperation written)
{
    /* OPTIMIZATION: the token after the first operand tells these forms */
    if (SyntaxElement suffix = syntax::postfix_suffix_token(written)) {
        if (suffix.is(PreprocessingOpOrPunc::Arrow) ||
            suffix.is(PreprocessingOpOrPunc::Dot)) {
            if (auto access = written.member_access())
                return member_access(access);
        } else if (suffix.is(PreprocessingOpOrPunc::LeftBracket)) {
            if (auto subscript = written.subscript())
                return subscript_operation(written, subscript);
        }
    }
    /* (first: the keyword reads as a simple-type-specifier too) */
    if (auto identification = written.typeid_operation())
        return type_identification(identification);
    if (auto call = written.call()) {
        if (call.callee().keyword() != StandardKeyword::None ||
            call.callee().extension_keyword() != ExtensionKeyword::None)
            return type_conversion(written, call.callee(), call.arguments());
        /* [expr.type.conv]/1: a simple-type-specifier followed by a
           parenthesized expression-list is a type conversion (of an
           enumeration, a class or a typedef-name here) */
        if (call.callee().is_identifier() &&
            !SyntaxRef(written).has(SyntaxFact::Call)) {
            auto looked_up = NameLookup(context).unqualified(
                context.name(call.callee()), call.callee());
            if (!looked_up)
                return also_items(looked_up.failure(), call.arguments());
            /* [namespace.udecl]/20: a dependent base's, with typename */
            if (auto using_ = looked_up->base_using();
                using_ && using_->typename_)
                return type_conversion(written, call.callee(),
                                       call.arguments());
            if (auto named = looked_up->first();
                named &&
                (named->as_enumeration() || named->as_type_alias() ||
                 named->as_class() ||
                 named->as_template_parameter() == TemplateParameterKind::Type))
                return type_conversion(written, call.callee(),
                                       call.arguments());
            /* [impl.clang]: __int128's predeclared typedef-names, which
               lookup finds no declaration of */
            if (!looked_up->first() &&
                (context.spells(call.callee(), "__int128_t") ||
                 (context.is_wasm() &&
                  context.spells(call.callee(), "__externref_t")) ||
                 context.spells(call.callee(), "__uint128_t")))
                return type_conversion(written, call.callee(),
                                       call.arguments());
            /* /1: "template-name ... placeholder for a deduced class type" */
            if (auto named = looked_up->first())
                if (auto of = named->as_template();
                    of && (of->templated() == DeclarationKind::Class ||
                           of->templated() == DeclarationKind::TypeAlias))
                    return type_conversion(written, call.callee(),
                                           call.arguments());
        }
        /* ... of a class or alias template's simple-template-id */
        if (!call.callee().is_token() &&
            call.callee().kind() == SyntaxKind::SimpleTemplateId) {
            SyntaxElement id =
                SimpleTemplateId(call.callee()).template_id().name();
            auto looked_up =
                NameLookup(context).unqualified(context.name(id), id);
            if (!looked_up)
                return also_items(looked_up.failure(), call.arguments());
            if (auto named = looked_up->first())
                if (auto of = injected_template(*named);
                    of && (of->templated() == DeclarationKind::Class ||
                           of->templated() == DeclarationKind::TypeAlias))
                    return type_conversion(written, call.callee(),
                                           call.arguments());
        }
        return function_call(call);
    }
    if (auto access = written.member_access())
        return member_access(access);
    if (auto cast = written.named_cast())
        return named_cast(written, cast);
    if (auto conversion = written.type_conversion()) {
        if (conversion.braced())
            return braced_type_conversion(written, conversion.type(),
                                          conversion.braced());
        return type_conversion(written, conversion.type(),
                               conversion.arguments());
    }
    if (auto incremented = written.increment())
        return increment(incremented.op(), incremented.operand(), true);
    if (auto subscript = written.subscript())
        return subscript_operation(written, subscript);
    return context.not_yet(written, "expr.post", "a postfix-expression");
}

/* [expr.sub]/1: "A postfix expression followed by an expression in
   square brackets is a postfix expression" (of a type-dependent operand
   alone so far: the built-in subscript waits for pointer arithmetic,
   [expr.add]) */
Analysed<Expression>
ExpressionRules::subscript_operation(PostfixOperation at,
                                     PostfixOperationSubscript written)
{
    SyntaxElement index = written.index();
    if (!index ||
        (!index.is_token() && InitializerClauses::accepts(index.kind())))
        return several_subscripts(at, written);
    auto array = place_operand(written.operand());
    /* [over.sub]/1: a braced-init-list is the operator[]'s argument */
    bool braced = !index.is_token() && BracedInitList::accepts(index.kind());
    Analysed<Expression> subscript = Failed{Failure::Diagnosed};
    if (braced)
        subscript =
            InitializationRules(context).braced_list(BracedInitList(index));
    else
        subscript = expression(index);
    if (auto poison = poisoned(array, subscript))
        return *poison;
    if (array->kind() == ExpressionKind::Property)
        return property_subscripted(*array, *subscript);
    if (auto dependent = dependent_operation(at, DependentForm::Subscript, 0,
                                             *array, *subscript))
        return *dependent;
    if (braced && !array->type().as_class() &&
        array->kind() != ExpressionKind::Property)
        return context.ill_formed(context.location(written.bracket()),
                                  "expr.sub",
                                  "array subscript is not an integer");
    return subscript_values(context.location(written.bracket()), *array,
                            *subscript);
}

/* P2128R6 (C++23's [expr.sub]/1): a postfix expression and an
   expression-list of none or several in square brackets, a class object's
   operator[] alone */
Analysed<Expression>
ExpressionRules::several_subscripts(PostfixOperation at,
                                    PostfixOperationSubscript written)
{
    /* (before C++23 the grammar's expression is missing: P2128R6) */
    if (!written.index() &&
        !context.has(LanguageFeature::MultidimensionalSubscript)) {
        (void)place_operand(written.operand());
        return context.ill_formed(written.bracket(), "expr.sub",
                                  "expected an expression in the subscript");
    }
    if (!context.has(LanguageFeature::MultidimensionalSubscript))
        return context.ill_formed(written.bracket(), "expr.sub",
                                  "a subscript of other than one expression "
                                  "is a C++23 extension");
    ScratchFrame<SyntaxElement> items(context.scratch);
    syntax::expression_list_items(written.index(), &items);
    auto object = place_operand(written.operand());
    if (!object)
        return also_items(object.failure(), written.index());
    ScratchFrame<Expression> operands(context.scratch);
    operands.append(*object);
    if (Checked analysed = call_arguments(items, &operands); !analysed)
        return analysed.failure();
    bool dependent = false;
    for (Expression operand : operands)
        dependent = dependent || operand.is_type_dependent() ||
                    operand.kind() == ExpressionKind::Dependent;
    if (dependent)
        return made_dependent(context.location(at), DependentForm::Subscript, 0,
                              operands.span(), none_value);
    return subscripts_values(context.location(written.bracket()), operands);
}

/* the subscript of operands[0] by the rest, however many (an
   instantiation's too) */
Analysed<Expression>
ExpressionRules::subscripts_values(Location at,
                                   const ScratchFrame<Expression> &operands)
{
    if (operands.size() == 2)
        return subscript_values(at, operands[0], operands[1]);
    if (!operands[0].type().as_class())
        return context.ill_formed(
            at, "expr.sub", "type '{}' does not provide a subscript operator",
            operands[0].type());
    ScratchFrame<Expression> arguments(context.scratch);
    for (uint32_t i = 1; i < operands.size(); i++)
        arguments.append(operands[i]);
    return object_subscript(at, operands[0], arguments);
}

/* [over.call.func]/1: "Of interest in [over.call.func] are only those
   function calls in which the postfix-expression ultimately contains an
   id-expression that denotes one or more functions.  Such a
   postfix-expression, perhaps nested arbitrarily deep in parentheses, has
   one of the following forms" (of them, a primary-expression that is an
   unqualified name; [basic.lookup.argdep]/1 looks up no more for one in
   parentheses).  Any other callee is [expr.call]/1's: a function lvalue or
   a prvalue of function pointer type, from sema/expression/
   postfix-expression.cpp's call */
/* [temp.dep.expr]: the call of `callee` with `arguments`, one of them
   type-dependent, made at instantiation */
Expression
ExpressionRules::dependent_call(Location at, Expression callee,
                                const ScratchFrame<Expression> &arguments,
                                DependentCallee written)
{
    ScratchFrame<Expression> operands(context.scratch);
    operands.append(callee);
    for (Expression argument : arguments)
        operands.append(argument);
    return made_dependent(at, DependentForm::Call,
                          static_cast<uint8_t>(written), operands.span(),
                          none_value);
}

/* the callee of a dependent call that is the name of `first` and the others
   lookup found beside it, `parenthesized` or not */
static DependentCallee written_callee(bool parenthesized,
                                      WrittenQualifier qualifier,
                                      Declaration first)
{
    if (parenthesized && qualifier.levels == 0 && !qualifier.global &&
        first.scope().kind() != ScopeKind::Class)
        return DependentCallee::ParenthesizedName;
    return DependentCallee::Plain;
}

/* [temp.dep.type]/1, /7.1, /9.2, /9.3: an argument of the current
   instantiation, or a type made from it, "a compound type constructed from
   any dependent type", makes a call's name dependent, [temp.dep]/2: its
   associated entities are the specialization's */
static bool associates_instantiation(Type type, OwnedArray<Type> &functions)
{
    Type t = type.without_reference();
    for (;;) {
        if (auto pointer = t.as_pointer())
            t = pointer->pointee();
        else if (auto array = t.as_array())
            t = array->element();
        else
            break;
    }
    if (auto member = t.as_member_pointer())
        return associates_instantiation(member->class_type(), functions) ||
               associates_instantiation(member->member_type(), functions);
    if (auto function = t.as_function_type()) {
        /* (a function type may name another twice, to any depth: each is
           asked once) */
        for (Type known : functions)
            if (known == t)
                return false;
        functions.append(t);
        bool associates =
            associates_instantiation(function->return_type(), functions);
        for (Type parameter : function->parameter_types())
            associates =
                associates || associates_instantiation(parameter, functions);
        return associates;
    }
    return ExpressionRules::of_current_instantiation(t);
}

bool ExpressionRules::associates_current_instantiation(Type type)
{
    OwnedArray<Type> functions;
    return associates_instantiation(type, functions);
}

/* the templated function of `t`, a member of the current instantiation */
static Optional<Function> current_member_template(Optional<Template> t)
{
    if (!t)
        return none_value;
    auto owner = t->scope().owner();
    if (!owner || !owner->as_class() || !owner->as_class()->is_pattern())
        return none_value;
    auto pattern = t->pattern();
    if (!pattern)
        return none_value;
    return pattern->as_function();
}

/* a call of `t`, a member template of the current instantiation, is the
   instantiation's: its object is type-dependent ([impl.clang]), its return
   type is deduced from a templated body ([dcl.spec.auto]/12), its
   constraint or a default template argument may name the class's
   parameters, and a specialization's type may be invalid with the class's
   arguments, another candidate then the one called ([temp.deduct]/8) */
static bool instantiation_decides(Optional<Template> t)
{
    return current_member_template(t).has_value();
}

/* whether the arguments of a call may convert to `parameters`: one of a
   dependent type, or an argument whose conversion overload resolution alone
   knows, may */
static bool may_take(Context &context, ParameterList parameters,
                     const ScratchFrame<Expression> &arguments)
{
    uint32_t i = 0;
    for (Parameter parameter : parameters) {
        if (i == arguments.size() || parameter.type.as_pack_expansion())
            break;
        Expression argument = arguments[i++];
        if (parameter.type.is_dependent() ||
            argument.type() == parameter.type ||
            argument.kind() == ExpressionKind::BracedList ||
            argument.kind() == ExpressionKind::OverloadSet)
            continue;
        auto sequence =
            ConversionSequenceRules(context).implicit(argument, parameter.type);
        if (sequence && sequence->form == ConversionSequence::Form::Bad)
            return false;
    }
    return true;
}

/* [impl.clang]: a call of non-static members of the current instantiation,
   whose object is type-dependent, that none of them takes `arguments`: an
   error of the instantiation, if there is one ([temp.res]/8) */
static bool none_takes(Context &context, const LookupResult &found,
                       const ScratchFrame<Expression> &arguments)
{
    uint32_t count = arguments.size();
    for (Declaration d : found) {
        Optional<Function> f = d.as_function();
        if (auto t = d.as_template(); t && t->pattern())
            f = t->pattern()->as_function();
        if (!f || f->is_static_member() || f->has_explicit_object())
            return false;
        /* (a base class's too, named in the class or of an object of it) */
        auto of = found.naming();
        if (!of)
            of = f->object_class();
        if (!of || !of->is_pattern())
            return false;
        ParameterList parameters = f->parameters();
        bool pack = false;
        for (Parameter parameter : parameters)
            pack = pack || parameter.type.as_pack_expansion();
        bool counted =
            pack || (count >= parameters.required() &&
                     (parameters.variadic() || count <= parameters.size()));
        if (counted && may_take(context, parameters, arguments))
            return false;
    }
    return !found.empty();
}

/* [dcl.spec.auto]/12: `t` is a function template whose return type its own
   definition, not at its end yet, deduces: a recursive call in it is the
   instantiation's to resolve ([impl.clang]) */
static bool within_its_deduction(Context &context, Optional<Template> t)
{
    if (!t || !t->pattern())
        return false;
    auto pattern = t->pattern()->as_function();
    auto in = context.enclosing_function();
    return pattern && in && *in == *pattern && pattern->has_undeduced_return();
}

/* [temp.dep]/1: overload resolution of a call of `found` is the
   instantiation's: an argument is type-dependent, or the object of one of the
   class's own member functions is ([impl.clang]), or a function's return
   type is deduced from a templated body ([dcl.spec.auto]/12), or its
   constraint, or that of a member template (whose default arguments may name
   the class's parameters), is one of the class's arguments */
bool ExpressionRules::waits_for_instantiation(
    const LookupResult &found, const ScratchFrame<Expression> &arguments)
{
    bool decides = false;
    for (Expression argument : arguments)
        decides = decides || argument.is_type_dependent() ||
                  of_template_block(argument.type()) ||
                  associates_current_instantiation(argument.type());
    DependentRanking ranking;
    for (Declaration d : found)
        if (auto f = d.as_function()) {
            auto of = f->object_class();
            decides =
                decides || (!f->is_static_member() && of && of->is_pattern()) ||
                ((f->has_undeduced_return() || f->trailing_requires_clause()) &&
                 f->is_templated());
            /* (a block's declaration of a function of this type) */
            decides =
                decides || (!of && f->scope().kind() == ScopeKind::Namespace &&
                            FunctionRules::has_dependent_type(*f));
            ranking.add(*f, arguments.size());
        } else if (d.as_base_using()) {
            /* ([namespace.udecl]/20: what a dependent base has of it) */
            decides = true;
        } else {
            decides = decides || instantiation_decides(d.as_template()) ||
                      within_its_deduction(context, d.as_template());
        }
    return decides || ranking.waits() || told_apart_by_heads(found) ||
           none_takes(context, found, arguments);
}

/* a parameter list's place among others: equal lists have equal keys */
static uint64_t parameters_key(ParameterList parameters)
{
    uint64_t key = parameters.size();
    for (Parameter parameter : parameters) {
        StoredType type = parameter.type.unqualified().stored();
        uint32_t referred = 0;
        if (auto compound = type.compound_record())
            referred = compound.value().hashed();
        else if (auto class_ = type.class_declaration())
            referred = class_.value().hashed();
        key = common::hash_combine(key, referred);
    }
    return key;
}

/* [temp.dep]/1: of the current instantiation, function templates of one
   parameter list differ in their template heads alone, whose defaults and
   constraints name the class's parameters: the instantiation's to choose
   among ([impl.clang]) */
bool ExpressionRules::told_apart_by_heads(const LookupResult &found)
{
    struct Head {
        uint64_t key;
        Template of;
        Function function;
    };
    OwnedArray<Head> heads;
    for (Declaration d : found)
        if (auto t = d.as_template())
            if (auto function = current_member_template(t))
                heads.append({.key = parameters_key(function->parameters()),
                              .of = *t,
                              .function = *function});
    std::sort(heads.begin(), heads.end(),
              [](const Head &a, const Head &b) { return a.key < b.key; });
    bool alike = false;
    for (uint32_t i = 0; i < heads.size(); i++)
        for (uint32_t j = i + 1; j < heads.size() && !alike; j++) {
            if (heads[j].key != heads[i].key)
                break;
            alike = !(heads[i].of == heads[j].of) &&
                    heads[i].function.parameters() ==
                        heads[j].function.parameters();
        }
    return alike;
}

void ExpressionRules::DependentRanking::add(Function f, uint32_t given)
{
    candidates++;
    if (!f.is_templated())
        return;
    ParameterList parameters = f.parameters();
    if (given < parameters.required() ||
        (given > parameters.size() && !parameters.variadic()))
        return;
    /* (the class of the current instantiation is known to be itself; an
       array's qualifiers are its elements') */
    for (Parameter parameter : parameters) {
        Type type = parameter.type.without_reference();
        dependent = dependent ||
                    (type.is_dependent() && !of_current_instantiation(type));
    }
}

/* [temp.dep.type]/9: an enumeration of a template's block, another type in
   each instantiation */
bool ExpressionRules::of_template_block(Type type)
{
    auto enumeration = type.as_enumeration();
    return enumeration && enumeration->scope().is_block() &&
           enumeration->is_pattern();
}

/* whether a lookup found one function alone, a non-static member */
static bool names_one_member(const LookupResult &found)
{
    uint32_t count = 0;
    for (Declaration d : found)
        if (d.as_function() || d.as_template())
            count++;
    return count == 1 && found.first()->as_function() &&
           found.has_non_static_member_function();
}

bool ExpressionRules::of_current_instantiation(Type type)
{
    if (auto enumeration = type.as_enumeration())
        return enumeration->is_pattern();
    auto c = type.as_class();
    return c && c->is_pattern();
}

bool ExpressionRules::has_deduced_subscript(Expression object)
{
    auto c = object.type().as_class();
    if (!c || !c->is_pattern())
        return false;
    Name subscript = Name::operator_of(PreprocessingOpOrPunc::LeftBracket);
    bool found = false;
    for (Declaration member : context.lookup_in(c->members(), subscript)) {
        Optional<Function> f = member.as_function();
        if (auto t = member.as_template(); t && t->pattern())
            f = t->pattern()->as_function();
        found = found || (f && f->name() == subscript &&
                          f->has_undeduced_return() && f->is_templated());
    }
    return found;
}

/* `*this` is of a class of the current instantiation with dependent bases,
   which may have any class for a base */
bool ExpressionRules::inside_dependent_bases()
{
    auto object = this_object();
    if (!object)
        return false;
    auto c = object->as_class();
    return c && c->is_pattern() && c->dependent_base_count() != 0;
}

bool ExpressionRules::derives_from_this_class(Class base)
{
    auto object = this_object();
    if (!object)
        return false;
    auto c = object->as_class();
    return c && c->derives_from(base);
}

bool ExpressionRules::converts_at_instantiation(Type source, Type destination)
{
    /* (another class's constructor, which may be a template, takes the
       specialization's type: `Label done(this)`) */
    if (auto made = destination.without_reference().as_class();
        made && !made->is_pattern() && !source.as_class() &&
        associates_current_instantiation(source))
        return true;
    /* (and to the current instantiation, whose constructors may take what is
       known only there: `iterator end() const { return 0; }`) */
    auto c = source.as_class();
    auto target = destination.without_reference().as_class();
    if ((target && target->is_pattern()) || (c && c->is_pattern())) {
        if (!target || !c)
            return true;
        /* (an object of a base class: made by its copy constructor or by a
           constructor template that takes the specialization) */
        if (c->derives_from(*target))
            return !destination.as_reference();
        return !(*target == *c);
    }
    /* (a pointer to it too, whose dependent bases may hold the other
       class) */
    auto pointer = source.as_pointer();
    auto to = destination.without_reference().as_pointer();
    if (!pointer || !to)
        return false;
    auto from = pointer->pointee().as_class();
    auto other = to->pointee().as_class();
    return from && other && from->is_pattern() &&
           from->dependent_base_count() != 0 && !(*other == *from) &&
           !from->derives_from(*other);
}

Analysed<Expression> ExpressionRules::implicit_conversion_call(
    PostfixOperationCall written, ConversionFunctionId conversion,
    Optional<NestedNameSpecifier> qualifier_written,
    const ScratchFrame<Expression> &arguments,
    const ScratchFrame<SyntaxElement> &written_arguments)
{
    Location at = context.location(conversion);
    DeclarationRules declarations(context);
    auto to = ConversionFunctionRules(declarations).conversion_type(conversion);
    if (!to)
        return to.failure();
    auto pointer = this_expression(at);
    if (!pointer)
        return pointer.failure();
    Expression object = new (context)
        Indirection(at, *pointer, pointer->type().as_pointer()->pointee());
    Name name = context.name(conversion);
    /* [class.qual]/1: B::operator T, looked up in B and called without
       virtual dispatch ([class.virtual]/15) */
    Optional<Class> naming;
    Type qualified_by = Type::placeholder();
    WrittenQualifier levels;
    if (qualifier_written) {
        auto written_qualifier = object_qualifier(*qualifier_written, object);
        if (!written_qualifier)
            return written_qualifier.failure();
        levels = written_qualifier->written;
        if (written_qualifier->dependent)
            qualified_by = *written_qualifier->dependent;
        else
            naming = *written_qualifier->region->owner()->as_class();
        if (naming)
            qualified_by = Type::of_class(*naming);
    }
    Type named =
        UsingRules(context).converting_qualifier(qualified_by, name, *to);
    /* [temp.dep.expr]/3: of a dependent type, chosen at instantiation */
    Optional<MemberLookup> member;
    if (!to->is_dependent() &&
        !(qualifier_written && qualified_by.is_dependent())) {
        auto found =
            member_lookup(at, conversion, at, object, name, false, naming, *to);
        if (!found)
            return found.failure();
        member = *found;
    }
    if (!member || member->dependent)
        return dependent_call(
            written.node,
            new (context) DependentMemberNode(at, object, named, false, levels),
            arguments);
    return member_function_call(
        conversion, at, name, member->object, member->found, arguments,
        written_arguments, context.last_location(written.node), none_value,
        none_value, naming.has_value(), member->through);
}

/* [temp.arg.explicit]: a call of the function templates `found` by the
   template-id's name, its explicit arguments; a dependent one's name is
   looked up again from `scope` */
bool names_static_member(LookupResult found)
{
    bool static_ = false;
    for (Declaration d : found) {
        Optional<Function> f = d.as_function();
        if (auto t = d.as_template(); t && t->pattern())
            f = t->pattern()->as_function();
        static_ = static_ || (f && !f->is_called_on_object());
    }
    return static_;
}

LookupResult template_candidates(LookupResult found)
{
    for (Declaration d : found)
        if (!d.as_function())
            return found;
    return {};
}

bool names_non_static_member(LookupResult found)
{
    bool non_static = false;
    for (Declaration d : found) {
        Optional<Function> f = d.as_function();
        if (auto t = d.as_template(); t && t->pattern())
            f = t->pattern()->as_function();
        non_static = non_static || (f && f->is_called_on_object());
    }
    return non_static;
}

Analysed<Expression> ExpressionRules::template_id_call(
    PostfixOperationCall written, SyntaxElement template_id, LookupResult found,
    bool argument_dependent, Scope scope,
    const ScratchFrame<Expression> &arguments,
    const ScratchFrame<SyntaxElement> &written_arguments,
    WrittenQualifier qualifier)
{
    syntax::UnqualifiedName written_id = syntax::unqualified_name(template_id);
    SyntaxElement id = written_id.name;
    Name name = context.name(id);
    Optional<Template> first;
    for (Declaration d : found)
        if (!first)
            first = d.as_template();
    /* [temp.names]/2.3: "the terminal name of ... an unqualified-id that
       ... finds one or more functions or finds nothing" names a template
       argument-dependent lookup finds */
    bool functions = true;
    for (Declaration d : found)
        functions = functions && d.as_function();
    if (!first && !(functions && argument_dependent))
        return context.ill_formed(id, "temp.names",
                                  "'{}' does not name a template", name);
    /* [temp.dep.candidate]: called with a type-dependent argument, or
       of a dependent explicit argument, the call is made at
       instantiation, the explicit arguments kept as a dependent
       specialization of the first template that takes them */
    bool dependent = false;
    for (Expression argument : arguments)
        dependent = dependent || argument.is_type_dependent() ||
                    associates_current_instantiation(argument.type());
    /* [temp.arg.explicit]/3: each template's explicit arguments,
       analysed once, here */
    ScratchFrame<SyntaxElement> items(context.scratch);
    if (written_id.arguments)
        template_argument_items(written_id.arguments, &items);
    ScratchFrame<TemplateArgument> given(context.scratch);
    ExplicitEnds ends;
    /* (asked where one template alone is found: its arguments are errors) */
    uint32_t templates = 0;
    for (Declaration d : found)
        templates += static_cast<uint32_t>(d.as_template().has_value());
    /* ([temp.dep]/1: the function a dependent call names is known at its
       instantiation; explicit arguments no template takes are its error) */
    bool others =
        templates == 1 &&
        (dependent || (argument_dependent &&
                       ArgumentDependentLookup(context, name, found, arguments)
                           .next()
                           .has_value()));
    if (Checked checked = explicit_arguments(context.location(id), template_id,
                                             found, items, given, ends, others);
        !checked)
        return checked.failure();
    for (TemplateArgument argument : given)
        dependent = dependent || context.is_dependent(argument);
    for (Declaration d : found)
        dependent = dependent || instantiation_decides(d.as_template());
    /* /2.3: of no template found, or of one that does not take them, the
       arguments are kept as they are written, for the ones
       argument-dependent lookup finds */
    bool refused = !first;
    bool taken = false;
    for (uint32_t end : ends) {
        refused = refused || (end & invalid_arguments);
        taken = taken || !(end & invalid_arguments);
    }
    Optional<Type> unfound;
    if (!first || !taken || (!dependent && refused)) {
        DeclarationRules declarations(context);
        auto written_name =
            TemplateArgumentRules(declarations)
                .written_member_name(Type::placeholder(),
                                     syntax::unqualified_name(template_id));
        if (!written_name)
            return written_name.failure();
        dependent =
            dependent || has_dependent_arguments(context, *written_name);
        unfound = *written_name;
    }
    if (!first && !dependent &&
        !ArgumentDependentLookup(context, name, found, arguments).next())
        return undeclared(id, name);
    if (dependent) {
        Type unresolved_id = Type::placeholder();
        /* (of the first template that takes them: `true` is no argument
           of one whose parameter is a type) */
        if (first && taken) {
            /* [temp.arg.explicit]: kept as written, each candidate of the
               instantiation converting them by itself */
            Optional<Template> takes;
            uint32_t i = 0;
            for (Declaration d : found) {
                auto t = d.as_template();
                if (!t)
                    continue;
                if (!takes && !(ends[i] & invalid_arguments))
                    takes = t;
                i++;
            }
            Template of = takes.value_or(*first);
            OwnedArray<TemplateArgument> kept;
            if (Checked read =
                    written_arguments_of(written_id.arguments, takes, kept);
                !read)
                return read.failure();
            unresolved_id = Specializations(context).written(
                of, {kept.data(), kept.size()});
        } else
            unresolved_id = *unfound;
        Expression unresolved = new (context)
            UnresolvedNameNode(id, name, scope, context.written_at(scope),
                               unresolved_id, qualifier);
        auto form = DependentCallee::Plain;
        if (auto one = found.first())
            form = written_callee(!argument_dependent, qualifier, *one);
        auto call = dependent_call(context.location(written.node), unresolved,
                                   arguments, form);
        if (Checked captured = LambdaRules(context).dependent_member_call(
                context.location(id), found, call, arguments, given.span());
            !captured)
            return captured.failure();
        return call;
    }
    /* [over.call.func]/3: "the implied object argument is (*this)" */
    auto object = implied_object(context.location(id), found);
    if (!object)
        return object.failure();
    if (*object)
        return member_function_call(id, context.location(id), name, **object,
                                    found, arguments, written_arguments,
                                    context.last_location(written.node),
                                    Optional<SyntaxElement>(template_id));
    return named_call(id, context.location(id), name, found, argument_dependent,
                      arguments, written_arguments,
                      ExplicitArguments{.given = given,
                                        .ends = ends,
                                        .written = template_id});
}

/* [impl.clang] a call of an ill-formed function template alone, `failed`
   to be found: it is no candidate */
Failed ExpressionRules::lost_candidate(
    SyntaxElement id, const ScratchFrame<Expression> &arguments, Failed failed)
{
    if (!id.is_identifier() ||
        !context.is_ill_formed_template(context.name(id)))
        return failed;
    for (Expression argument : arguments)
        if (argument.is_type_dependent())
            return failed;
    return context.ill_formed(id, "over.match.viable",
                              "no matching function for call to '{}'",
                              context.name(id));
}

/* [over.call.func]/2: a call of the member `member` of an object, as looked
   up */
Analysed<Expression> ExpressionRules::member_call(const WrittenCall &call,
                                                  const MemberLookup &member)
{
    if (member.dependent) {
        auto target = member_expression(member);
        if (!target)
            return target.failure();
        return dependent_call(context.location(call.written.node), *target,
                              call.arguments);
    }
    bool functions = member.found.all_functions();
    /* [temp.dep]/1: a type-dependent argument: overload resolution is
       the instantiation's (its object analysed already, `->` gone) */
    bool waits = waits_for_instantiation(member.found, call.arguments);
    /* [temp.dep.expr]/3: ... as are a template-id's dependent
       arguments */
    Optional<Type> named;
    Type qualifier = Type::placeholder();
    if (member.naming)
        qualifier = Type::of_class(*member.naming);
    Optional<SyntaxElement> written = member.specified;
    /* ([class.conv.fct]/1: the type is of the name) */
    if (member.name.is_conversion())
        written = member.member;
    if (written && context.scope().is_templated()) {
        DeclarationRules declarations(context);
        auto written_name =
            TemplateArgumentRules(declarations)
                .written_member_name(qualifier,
                                     syntax::unqualified_name(*written));
        if (!written_name)
            return written_name.failure();
        named = *written_name;
        waits = waits || has_dependent_arguments(context, *written_name);
    }
    if (functions && waits) {
        Type written_as =
            named.value_or(context.dependent_name_type(qualifier, member.name));
        /* (E1->f as it is written, for the symbol) */
        Expression target = new (context) DependentMemberNode(
            member.place, member.arrow_object.value_or(member.object),
            written_as, member.arrow_object.has_value(),
            member.written_qualifier);
        return dependent_call(context.location(call.written.node), target,
                              call.arguments);
    }
    if (functions)
        return member_function_call(
            member.member, member.place, member.name, member.object,
            member.found, call.arguments, call.items,
            context.last_location(call.written.node), member.specified,
            none_value, member.qualified, member.through);
    /* (a data member's value is called through, a static one's too:
       [expr.call]/1; its object, analysed already, is not analysed again) */
    Declaration named_first = *member.found.first();
    if (!named_first.as_data_member() && !named_first.as_property() &&
        !named_first.as_variable() && !named_first.as_enumerator())
        return context.not_yet(member.place, "class.mem",
                               "a call of a member other than a "
                               "function or data member");
    auto target = member_expression(member);
    if (target && target->kind() == ExpressionKind::Property)
        target = property_read(*target);
    if (!target)
        return target.failure();
    return call_through(call.written, *target, call.arguments, call.items);
}

/* [temp.names]/8: a template-id of one names an object, called through */
static bool names_variable_template(const LookupResult &found)
{
    auto first = found.first();
    if (!first)
        return false;
    auto t = first->as_template();
    return t && t->templated() == DeclarationKind::Variable;
}

/* what a call of a template-id is told to search with: the arguments, and how
   many template arguments are written */
Context::SearchedWith
ExpressionRules::searched_by_template_id(const WrittenCall &call,
                                         SyntaxElement template_id) const
{
    auto searched = ArgumentDependentLookup::searched_by_call(
        context, call.arguments.span());
    ScratchFrame<SyntaxElement> items(context.scratch);
    if (auto written = syntax::unqualified_name(template_id).arguments)
        template_argument_items(written, &items);
    searched.specified = items.size();
    return searched;
}

/* [temp.arg.explicit]/2: "Template arguments can be specified when
   referring to a function template specialization that is not a
   specialization of a constructor template by qualifying the function
   template name with the list of template-arguments"; /8 (C++20): a
   template-id called finds functions by argument-dependent lookup */
Analysed<Expression>
ExpressionRules::template_name_call(const WrittenCall &call)
{
    SyntaxElement id = syntax::unqualified_name(call.name).name;
    NameLookup lookup(context);
    auto looked_up = context.watch()
                         ? ArgumentDependentLookup::found_for(
                               context, lookup, none_value, context.name(id),
                               context.location(id),
                               searched_by_template_id(call, call.name))
                         : lookup.unqualified(context.name(id), id);
    /* (one that waits is looked up again, but for that there is a template) */
    if (looked_up && context.watch() && !looked_up->has_function_template())
        looked_up = lookup.unqualified(context.name(id), id);
    if (!looked_up)
        return lost_candidate(id, call.arguments, looked_up.failure());
    /* [expr.type.conv]: a builtin template's simple-template-id is a
       type */
    if (looked_up->empty() && context.is_reserved(context.name(id)) &&
        context.builtin_template(context.name(id), context.location(id)))
        return type_conversion(call.written.node, call.written.callee(),
                               call.written.arguments());
    if (names_variable_template(*looked_up))
        return call_through(call);
    LookupResult found = *looked_up;
    if (!call.parenthesized)
        found = template_candidates(found);
    return template_id_call(call.written, call.name, found, !call.parenthesized,
                            context.scope(), call.arguments, call.items);
}

/* a call of the unqualified name `name` that waits for the instantiation
   ([temp.dep.candidate]), `found` where it is written */
Analysed<Expression> ExpressionRules::waiting_call(const WrittenCall &call,
                                                   Name name,
                                                   const LookupResult &found)
{
    /* [class.mfct.non-static]/3: (*this).name in a signature, whose
       symbol says so ([impl.clang]: of the one function there is) */
    if (names_one_member(found) && !context.enclosing_function() &&
        implies_object(*found.first())) {
        Location at = context.location(call.name);
        auto object = implicit_object(at, *found.first());
        if (!object)
            return object.failure();
        return dependent_call(
            call.written.node,
            new (context) DependentMemberNode(
                at, *object,
                context.dependent_name_type(Type::placeholder(), name), false),
            call.arguments);
    }
    Expression unresolved = new (context) UnresolvedNameNode(
        call.name, name, context.scope(), context.next_declaration(), {},
        found.empty() && is_builtin_function(context, name));
    auto made = dependent_call(context.location(call.written.node), unresolved,
                               call.arguments);
    if (Checked captured = LambdaRules(context).dependent_member_call(
            context.location(call.name), found, made, call.arguments);
        !captured)
        return captured.failure();
    return made;
}

/* a call of the unqualified name `name`, of which unqualified lookup found
   nothing (`found`) */
Analysed<Expression> ExpressionRules::undeclared_call(const WrittenCall &call,
                                                      Name name,
                                                      const LookupResult &found)
{
    /* [basic.lookup.argdep]/3: "The set of declarations found by the
       lookup of the name is the union of X and Y": Y alone when X is
       empty */
    if (!call.parenthesized &&
        ArgumentDependentLookup(context, name, found, call.arguments).next())
        return named_call(call.name, name, found, true, call.arguments,
                          call.items);
    /* [lex.name]/3: a reserved name is the implementation's: a
       builtin, which sema declares none of yet */
    if (context.is_builtin_of_clang(name))
        return context.not_yet(call.name, "lex.name",
                               "a builtin of the implementation");
    return undeclared(call.name, name);
}

/* [basic.lookup.argdep]/2: whether the entities associated with `type` are
   those of `region` at most, a class of it without friends or base classes
   among them: the lookup by arguments finds there what unqualified lookup
   found */
static bool associates_only(Type type, Scope region)
{
    for (;;) {
        if (auto pointer = type.as_pointer())
            type = pointer->pointee();
        else if (auto array = type.as_array())
            type = array->element();
        else
            break;
    }
    if (type.fundamental_type() != FundamentalType::None)
        return true;
    auto c = type.as_class();
    if (!c || !(Declaration(*c).scope() == region) || !c->is_defined() ||
        c->specialization() || c->is_closure() || c->first_friend())
        return false;
    BaseList bases = c->bases();
    return bases.begin() == bases.end();
}

/* a parameter's or a return type that a call has nothing to complete,
   destroy or instantiate for */
static bool is_plain_passed(Type type)
{
    return type.fundamental_type() != FundamentalType::None ||
           (type.as_pointer() && !type.is_dependent());
}

/* OPTIMIZATION: [over.match]/3: one function of a namespace, no template, that
   takes as many arguments, is the one called, whatever the conversions
   (initializing its parameters does them): most calls of C-like code.  What a
   template, a class passed by value, an attribute's condition or an
   unevaluated operand adds is the general path's */
Optional<Function>
ExpressionRules::alone_called(const LookupResult &found,
                              const ScratchFrame<Expression> &arguments)
{
    auto entry = found.first_entry();
    if (!entry || entry->is_using() || context.watch() ||
        context.early_definitions || context.several_module_units() ||
        !context.waiting_bodies.empty() || context.within.unevaluated ||
        context.scope().is_templated())
        return none_value;
    auto f = found.only_function();
    if (!f || f->scope().kind() != ScopeKind::Namespace ||
        f->specialization() || f->instantiated_from() ||
        f->constexpr_kind() != ConstexprKind::None ||
        f->has_undeduced_return() || f->trailing_requires_clause() ||
        f->is_ignored() || f->is_refused() || f->is_deleted() || f->is_main() ||
        EnableIfRules::has_conditions(*f) || !is_plain_passed(f->return_type()))
        return none_value;
    ParameterList parameters = f->parameters();
    if (arguments.size() != parameters.size() &&
        (arguments.size() < parameters.size() || !parameters.variadic()))
        return none_value;
    for (Parameter parameter : parameters)
        if (!is_plain_passed(parameter.type))
            return none_value;
    for (Expression argument : arguments)
        if (argument.kind() == ExpressionKind::BracedList ||
            argument.kind() == ExpressionKind::OverloadSet ||
            argument.is_type_dependent() ||
            !associates_only(argument.type(), f->scope()))
            return none_value;
    return f;
}

Analysed<Expression> ExpressionRules::plain_call(const WrittenCall &call,
                                                 Function f)
{
    Location place = context.location(call.name);
    if (Checked usable = available(context, place, f); !usable)
        return usable.failure();
    /* (one that waits for no instantiation: only its linkage is asked of) */
    LinkageRules(context).use(f, place);
    ScratchFrame<Type> parameters(context.scratch);
    for (Parameter parameter : f.parameters())
        parameters.append(parameter.type);
    ScratchFrame<ConversionSequence> unranked(context.scratch);
    ScratchFrame<Expression> converted(context.scratch);
    auto passed = pass_arguments(call.name, place, parameters, call.arguments,
                                 call.items, unranked, 0, &converted, f);
    if (!passed)
        return passed.failure();
    return new (context) CallExpression(place, f, converted);
}

/* [over.call.func]/3: a call of an unqualified name */
Analysed<Expression> ExpressionRules::unqualified_call(const WrittenCall &call)
{
    /* [over.call.func]/3: "the name is looked up in the context of the
       function call following the normal rules for name lookup": the
       candidates are the functions it finds, in one scope */
    Name name = context.name(call.name);
    NameLookup lookup(context);
    /* (that nothing declares a builtin's name says more than which functions
       there are) */
    auto looked_up = context.watch() && !is_builtin_function(context, name)
                         ? ArgumentDependentLookup::found_for(
                               context, lookup, none_value, name,
                               context.location(call.name),
                               ArgumentDependentLookup::searched_by_call(
                                   context, call.arguments.span()))
                         : lookup.unqualified(name, call.name);
    if (!looked_up)
        return lost_candidate(call.name, call.arguments, looked_up.failure());
    LookupResult found = *looked_up;
    if (!call.parenthesized)
        if (auto f = alone_called(found, call.arguments))
            return plain_call(call, *f);
    if (found.base_using())
        return dependent_call(context.location(call.written.node),
                              dependent_base_member(call.name, found),
                              call.arguments);
    /* [temp.dep.candidate]: a name called with a type-dependent
       argument is looked up again at instantiation, by ADL too, from
       where it was written ([temp.res]/10: the functions declared
       before the definition, which lookup from here finds) */
    bool dependent_arguments = waits_for_instantiation(found, call.arguments);
    if (found.empty() && builtin_waits(name, call.arguments))
        dependent_arguments = true;
    /* [impl.clang]: a builtin, which no declaration names */
    if (found.empty() && !dependent_arguments && call.name.is_identifier()) {
        auto builtin = builtin_call(call.name, context.location(call.name),
                                    name, call.arguments, call.items,
                                    context.last_location(call.written.node));
        if (!builtin)
            return builtin.failure();
        if (*builtin)
            return **builtin;
    }
    /* [basic.lookup.argdep]/3: nothing is looked up by the arguments where a
       class member is found: (f)() is f() */
    bool as_name = !call.parenthesized;
    if (auto first = found.first())
        as_name = as_name || first->scope().kind() == ScopeKind::Class;
    if (dependent_arguments && as_name &&
        (found.empty() || found.first()->as_function() ||
         found.first()->as_template()))
        return waiting_call(call, name, found);
    /* [over.call.func]/3: (f)(a) calls the set f names, no
       argument-dependent lookup */
    if (dependent_arguments && call.parenthesized && !found.empty() &&
        (found.first()->as_function() || found.first()->as_template()))
        return call_through(call);
    if (found.empty() && !call.parenthesized && call.name.is_identifier())
        if (DependentBaseLookup(context).names_known_type(name))
            return type_conversion(call.written.node, call.written.callee(),
                                   call.written.arguments());
    bool may_wait = as_name && !names_non_static_member(found) &&
                    DependentBaseLookup(context).calls_wait();
    if (found.empty() && may_wait &&
        !ArgumentDependentLookup(context, name, found, call.arguments).next())
        return waiting_call(call, name, found);
    if (found.empty())
        return undeclared_call(call, name, found);
    if (auto t = found.first()->as_template();
        t && t->templated() == DeclarationKind::Class)
        return context.not_yet(call.name, "over.match.class.deduct",
                               "class template argument deduction");
    /* [over.call.func]/3: "If the name resolves to a non-member
       function ... the function call is an ordinary unqualified
       function call": a name of functions; of an object, the call is
       through its value */
    if (!found.all_functions())
        return call_through(call);
    /* [over.call.func]/3: "If the keyword this is in scope and refers
       to class T, or a derived class of T, then the implied object
       argument is (*this)" */
    auto object = implied_object(context.location(call.name), found);
    if (!object)
        return object.failure();
    if (*object)
        return member_function_call(call.name, name, **object, found,
                                    call.arguments, call.items,
                                    context.last_location(call.written.node));
    if (!may_wait)
        return named_call(call.name, name, found, !call.parenthesized,
                          call.arguments, call.items);
    bool none_viable = false;
    auto made = named_call(call.name, context.location(call.name), name, found,
                           !call.parenthesized, call.arguments, call.items,
                           none_value, none_value, none_viable);
    if (none_viable)
        return waiting_call(call, name, found);
    return made;
}

/* the functions and function templates of `found` are all there is */
static bool names_functions(const LookupResult &found)
{
    bool functions = true;
    for (Declaration d : found) {
        auto f = d.as_function();
        if (auto t = d.as_template(); t && t->pattern())
            f = t->pattern()->as_function();
        functions = functions && f;
    }
    return functions;
}

/* a call of functions `found` as `identifier` in `region`, that waits for the
   instantiation */
Analysed<Expression> ExpressionRules::waiting_qualified_call(
    const WrittenCall &call, SyntaxElement identifier,
    const QualifiedRegion &region, const LookupResult &found,
    WrittenQualifier written_before)
{
    Name name = context.name(identifier);
    auto capturing = [&](Expression made) -> Analysed<Expression> {
        if (Checked captured = LambdaRules(context).dependent_member_call(
                context.location(identifier), found, made, call.arguments);
            !captured)
            return captured.failure();
        return made;
    };
    if (region.kind() == QualifiedRegion::Kind::Class) {
        Type of = Type::of_class(*region.owner()->as_class());
        return capturing(dependent_call(
            call.written.node,
            new (context) DependentScopeNameNode(
                identifier, context.dependent_name_type(of, name),
                written_before, found.only_function()),
            call.arguments));
    }
    Expression unresolved = new (context)
        UnresolvedNameNode(identifier, name, region.members(),
                           context.written_at(region.members()), written_before,
                           false, found.only_function());
    return capturing(
        dependent_call(call.written.node, unresolved, call.arguments));
}

/* [class.mfct.non-static]/3: a call X::f() of the non-static members `found`
   in the class `region`: (*this).X::f(), the object as one of X */
Analysed<Expression> ExpressionRules::implied_qualified_call(
    const WrittenCall &call, SyntaxElement identifier,
    const QualifiedRegion &region, const LookupResult &found)
{
    Name name = context.name(identifier);
    Class naming = *region.owner()->as_class();
    Location place = context.location(identifier);
    auto object = implied_object(place, found);
    if (!object)
        return object.failure();
    auto target =
        member_lookup(place, identifier, place, **object, name, false, naming);
    if (!target)
        return target.failure();
    return member_function_call(identifier, place, name, target->object,
                                target->found, call.arguments, call.items,
                                context.last_location(call.written.node),
                                none_value, none_value, true, target->through);
}

/* a call of `identifier`, qualified by `region` as `written_before` */
Analysed<Expression> ExpressionRules::qualified_name_call(
    const WrittenCall &call, SyntaxElement identifier,
    const QualifiedRegion &region, WrittenQualifier written_before)
{
    Name name = context.name(identifier);
    auto found = QualifiedNameRules(context).lookup_called(
        region, name, context.location(identifier),
        context.watch() ? ArgumentDependentLookup::searched_by_call(
                              context, call.arguments.span())
                        : Context::SearchedWith());
    if (!found)
        return found.failure();
    if (found->empty() && is_unknown_specialization(region)) {
        auto target = expression(call.name);
        if (!target)
            return target.failure();
        return dependent_call(context.location(call.written.node), *target,
                              call.arguments);
    }
    /* [impl.clang]: a builtin is a name of the global namespace,
       ::__builtin_fabs too */
    if (found->empty() && region.kind() == QualifiedRegion::Kind::Global &&
        identifier.is_identifier()) {
        auto builtin = builtin_call(identifier, context.location(identifier),
                                    name, call.arguments, call.items,
                                    context.last_location(call.written.node));
        if (!builtin)
            return builtin.failure();
        if (*builtin)
            return **builtin;
    }
    if (found->empty())
        return not_found_in(context, identifier, region, "member");
    /* [expr.type.conv]/1: "A simple-type-specifier or typename-specifier
       followed by a parenthesized optional expression-list": the parser
       takes a name for a type's where it knows the class, which an argument
       of a template template-parameter may be */
    if (auto named = found->first();
        named->as_class() || named->as_type_alias() || named->as_enumeration())
        return type_conversion(call.written.node, call.written.callee(),
                               call.written.arguments());
    if (!names_functions(*found))
        return call_through(call);
    /* [class.static]/1: "A static member s of class X may be referred to
       using the qualified-id expression X::s"; a non-static one is called
       through (*this) */
    bool of_object = names_non_static_member(*found);
    bool implied = of_object && implies_object(*found->first());
    /* [temp.dep.expr]/3, [temp.dep.type]/4: a member of the current
       instantiation called with a type-dependent argument is chosen at
       instantiation; [temp.dep.type]/6: whether `this` is of the class named
       may be a dependent base's to say */
    if (waits_for_instantiation(*found, call.arguments) ||
        (of_object && !implied && inside_dependent_bases()))
        return waiting_qualified_call(call, identifier, region, *found,
                                      written_before);
    if (implied)
        return implied_qualified_call(call, identifier, region, *found);
    return named_call(identifier, name, *found, false, call.arguments,
                      call.items);
}

/* [over.call.func]/3: "In unqualified function calls, the name is not
   qualified by an -> or . operator and has the more general form of a
   primary-expression.  The name is looked up in the context of the
   function call following the normal rules for name lookup in
   expressions ([basic.lookup])": a qualified-id's in the namespace it
   names ([namespace.qual]); no argument-dependent lookup follows
   ([basic.lookup.argdep]/1: "When the postfix-expression in a function
   call ([expr.call]) is an unqualified-id") */
Analysed<Expression> ExpressionRules::qualified_call(const WrittenCall &call)
{
    QualifiedId qualified_id(call.name);
    SyntaxElement identifier = qualified_id.identifier();
    SyntaxElement unqualified = qualified_id.unqualified_id();
    if (ConversionFunctionId conversion =
            syntax::conversion_declarator_id(unqualified))
        return implicit_conversion_call(call.written, conversion,
                                        qualified_id.nested_name_specifier(),
                                        call.arguments, call.items);
    if (!identifier && unqualified && names_function(unqualified))
        identifier = unqualified;
    SyntaxElement template_id = syntax::template_of_qualified_id(qualified_id);
    if (!template_id && !identifier)
        return call_through(call);
    auto specifier = qualifier(context, qualified_id.nested_name_specifier());
    if (!specifier)
        return specifier.failure();
    /* [temp.dep.expr]/3: a dependent qualifier's member is called
       as the instantiation finds it */
    if (specifier->dependent) {
        auto target = expression(call.name);
        if (!target)
            return target.failure();
        return dependent_call(context.location(call.written.node), *target,
                              call.arguments);
    }
    if (!specifier->region)
        return call_through(call);
    QualifiedRegion region = *specifier->region;
    if (template_id) {
        SyntaxElement id = syntax::unqualified_name(template_id).name;
        bool of_class = region.kind() == QualifiedRegion::Kind::Class;
        if (of_class || region.kind() == QualifiedRegion::Kind::Namespace ||
            region.kind() == QualifiedRegion::Kind::Global) {
            Context::SearchedWith searched;
            if (context.watch())
                searched = searched_by_template_id(call, template_id);
            auto found = QualifiedNameRules(context).lookup_called(
                region, context.name(id), context.location(id), searched);
            if (!found)
                return found.failure();
            if (found->empty() && !of_class)
                return not_found_in(context, id, region, "member");
            if (names_variable_template(*found))
                return call_through(call);
            /* ([class.static]/1: a class's static member function templates,
               too, called without an object; the others through (*this)) */
            if (!found->empty() && (!of_class || names_functions(*found)))
                return template_id_call(call.written, template_id, *found,
                                        false, region.members(), call.arguments,
                                        call.items, specifier->written);
        }
    }
    if (identifier)
        return qualified_name_call(call, identifier, region,
                                   specifier->written);
    return call_through(call);
}

Analysed<Expression>
ExpressionRules::function_call(PostfixOperationCall written)
{
    SyntaxElement callee = written.callee();
    SyntaxElement name_written = syntax::without_parentheses(callee);
    bool parenthesized = !(name_written == callee);

    ScratchFrame<SyntaxElement> written_arguments(context.scratch);
    syntax::expression_list_items(written.arguments(), &written_arguments);
    /* [over.call.func]/2: "In qualified function calls, the name to be
       resolved is an id-expression and is preceded by an -> or .
       operator.": the object and the member's lookup first (clang reports
       them before the arguments) */
    Optional<MemberLookup> member;
    if (!name_written.is_token() && QualifiedId::accepts(name_written.kind()))
        if (syntax::DestructorName name = syntax::destructor_name(name_written);
            name.type)
            return own_destructor_call(written, name);
    if (!name_written.is_token() &&
        PostfixOperation::accepts(name_written.kind()))
        if (auto access = PostfixOperation(name_written).member_access()) {
            auto destroyed = destructor_call(written, access);
            if (!destroyed)
                return also_items(destroyed.failure(), written.arguments());
            if (*destroyed)
                return **destroyed;
            auto looked_up = member_lookup(access);
            if (!looked_up)
                return also_items(looked_up.failure(), written.arguments());
            member = *looked_up;
        }
    Restore<Optional<Location>> start(context.within.callee_start,
                                      Optional<Location>());
    ScratchFrame<Expression> arguments(context.scratch);
    if (!member)
        context.within.callee_start = context.location(written.node);
    if (Checked analysed = call_arguments(written_arguments, &arguments);
        !analysed)
        return analysed.failure();
    WrittenCall call{.written = written,
                     .name = name_written,
                     .parenthesized = parenthesized,
                     .arguments = arguments,
                     .items = written_arguments};
    if (member)
        return member_call(call, *member);
    if (syntax::is_template_id(name_written))
        return template_name_call(call);
    /* [class.conv.fct]: operator T() in a member function, of (*this) */
    if (ConversionFunctionId conversion =
            syntax::conversion_declarator_id(call.name);
        conversion && !call.name.is_token() &&
        ConversionFunctionId::accepts(call.name.kind()))
        return implicit_conversion_call(call.written, conversion, none_value,
                                        call.arguments, call.items);
    if (names_function(name_written))
        return unqualified_call(call);
    if (!name_written.is_token() && QualifiedId::accepts(name_written.kind()))
        return qualified_call(call);
    return call_through(call);
}

/* [expr.call]/7: "When a function is called, each parameter shall be
   initialized with its corresponding argument": the arguments analysed,
   in order */
Checked ExpressionRules::call_arguments(
    const ScratchFrame<SyntaxElement> &written_arguments,
    ScratchFrame<Expression> *out)
{
    /* (every argument's errors, not the first one's alone) */
    Failures failures;
    ExpansionChecks checks(context);
    for (SyntaxElement argument : written_arguments) {
        /* [temp.variadic]/5: of the argument before it */
        if (argument.is(PreprocessingOpOrPunc::Ellipsis)) {
            if (context.lambda_without_packs)
                (void)no_unexpanded_pack(argument);
            if (failures)
                continue;
            checks.expanded(argument, out->back());
            auto expansion = pack_expansion(argument, out->back());
            if (expansion)
                out->set(out->size() - 1, *expansion);
            failures.add(expansion);
            continue;
        }
        context.lambda_without_packs = false;
        checks.begin();
        auto analysed = InitializationRules(context).clause(argument);
        if (analysed)
            out->append(*analysed);
        failures.add(analysed);
    }
    if (failures)
        return failures.failed();
    return done;
}

Failed ExpressionRules::also(Failed failed, SyntaxElement clause)
{
    Failures failures;
    failures.add(failed);
    failures.add(InitializationRules(context).clause(clause));
    return failures.failed();
}

Failed ExpressionRules::also_each(Failed failed,
                                  const ScratchFrame<SyntaxElement> &items)
{
    Failures failures;
    failures.add(failed);
    ScratchFrame<Expression> arguments(context.scratch);
    failures.add(call_arguments(items, &arguments));
    return failures.failed();
}

Failed ExpressionRules::also_items(Failed failed, SyntaxElement list)
{
    ScratchFrame<SyntaxElement> items(context.scratch);
    syntax::expression_list_items(list, &items);
    return also_each(failed, items);
}

/* [temp.res]/8: explicit arguments that `t` alone does not take
   and that depend on a template parameter: the instantiation's deduction
   fails with them, as written in `kept` */
bool ExpressionRules::misfits_at_instantiation(
    Template t, const ScratchFrame<SyntaxElement> &items, SyntaxElement written,
    OwnedArray<TemplateArgument> &kept)
{
    {
        Diagnostics::Trap trap(context);
        ScratchFrame<TemplateArgument> its(context.scratch);
        DeclarationRules declarations(context);
        Checked checked =
            TemplateArgumentRules(declarations)
                .template_arguments(t, items, written, &its, true);
        if (checked || checked.failure().why == Failure::Unsupported)
            return false;
        trap.answered();
    }
    Diagnostics::Trap trap(context);
    Checked read = written_arguments_of(
        syntax::unqualified_name(written).arguments, none_value, kept);
    if (!read)
        trap.answered();
    bool dependent = false;
    for (const TemplateArgument &argument : kept)
        dependent = dependent || context.awaits_instantiation(argument);
    if (read && dependent)
        return true;
    kept.resize(0);
    return false;
}

/* [temp.arg.explicit]/3: a template-id's arguments `specified` read for
   each template of `found` in order, into `given`, each one's end in
   `ends` (`items`, the arguments as written, and `given` the caller's
   frames, opened in that order: the scratch frames are a stack) */
Checked ExpressionRules::explicit_arguments(
    Location place, Optional<SyntaxElement> specified,
    const LookupResult &found, const ScratchFrame<SyntaxElement> &items,
    ScratchFrame<TemplateArgument> &given, ExplicitEnds &ends, bool others)
{
    if (!specified)
        return done;
    uint32_t overloads = 0;
    for (Declaration d : found)
        overloads += static_cast<uint32_t>(static_cast<bool>(d.as_template()));
    for (Declaration d : found) {
        auto t = d.as_template();
        if (!t)
            continue;
        /* [temp.deduct]/2: arguments of too many or of another kind than
           the template's fail its deduction alone (of the only template
           they are errors) */
        OwnedArray<TemplateArgument> made;
        if (overloads == 1 && !others && context.scope().is_templated() &&
            misfits_at_instantiation(*t, items, *specified, made)) {
            for (const TemplateArgument &argument : made)
                given.append(argument);
            ends.append(given.size());
            continue;
        }
        {
            ScratchFrame<TemplateArgument> its(context.scratch);
            DeclarationRules rules(context);
            if (overloads == 1 && !others) {
                if (Checked checked =
                        TemplateArgumentRules(rules).template_arguments(
                            *t, items, *specified, &its, true);
                    !checked)
                    return checked.failure();
            } else {
                Diagnostics::Trap trap(context);
                Checked checked =
                    TemplateArgumentRules(rules).template_arguments(
                        *t, items, *specified, &its, true);
                if (!checked && checked.failure().why == Failure::Unsupported)
                    return checked.failure();
                if (!checked) {
                    /* (of a template-id that is itself an argument read for
                       several templates: no error of theirs) */
                    trap.answered();
                    ends.append(invalid_arguments | given.size());
                    continue;
                }
            }
            for (TemplateArgument argument : its)
                made.append(argument);
        }
        for (const TemplateArgument &argument : made)
            given.append(argument);
        ends.append(given.size());
    }
    return done;
}

/* the explicit arguments of the `i`th template explicit_arguments read */
CheckedSpan<const TemplateArgument>
ExpressionRules::explicit_of(CheckedSpan<const TemplateArgument> given,
                             const ExplicitEnds &ends, uint32_t i)
{
    uint32_t start = 0;
    if (i > 0)
        start = ends[i - 1] & ~invalid_arguments;
    return {given.data() + start, (ends[i] & ~invalid_arguments) - start};
}

Analysed<Optional<Function>> ExpressionRules::argument_dependent_template(
    Template t, CandidateFunctions &candidates, SyntaxElement template_id)
{
    /* (copied: the candidate's deduction may move the scratch frames) */
    OwnedArray<TemplateArgument> given;
    {
        ScratchFrame<SyntaxElement> items(context.scratch);
        if (SyntaxElement list =
                syntax::unqualified_name(template_id).arguments)
            template_argument_items(list, &items);
        /* [temp.deduct]/2: arguments the template cannot take: it is no
           candidate */
        if (!t.first_pack() && items.size() > t.parameter_count())
            return Optional<Function>();
        ScratchFrame<TemplateArgument> read(context.scratch);
        Diagnostics::Trap trap(context);
        DeclarationRules declarations(context);
        if (Checked checked =
                TemplateArgumentRules(declarations)
                    .template_arguments(t, items, template_id, &read, true);
            !checked) {
            if (checked.failure().why == Failure::Unsupported)
                return checked.failure();
            return Optional<Function>();
        }
        for (TemplateArgument argument : read)
            given.append(argument);
    }
    return candidates.of(t, {given.data(), given.size()});
}

Checked
ExpressionRules::written_arguments_of(SyntaxElement list,
                                      Optional<Template> takes,
                                      OwnedArray<TemplateArgument> &kept)
{
    DeclarationRules declarations(context);
    auto read =
        TemplateArgumentRules(declarations).dependent_arguments(list, takes);
    if (!read)
        return read.failure();
    /* (copied: the specialization made of them appends to their table) */
    for (TemplateArgument argument : context.specialization(*read).arguments())
        kept.append(argument);
    return done;
}

/* [over.match.funcs]/7, [temp.over]/1: the candidates of `found`: each
   function, and of each function template the specialization deduction
   finds, its explicit arguments first ([temp.arg.explicit]/3: by
   template in order (`specified`), or one list for every template (an
   instantiation's call, `substituted`)); /4: a template-id names
   templates alone */
Checked ExpressionRules::consider_found(
    OverloadResolution &resolution, const LookupResult &found,
    const ScratchFrame<Expression> &arguments,
    Optional<ExplicitArguments> specified,
    Optional<CheckedSpan<const TemplateArgument>> substituted)
{
    CandidateFunctions candidates(context, arguments, resolution.implied(),
                                  resolution.where());
    if (!specified && !substituted)
        return candidates.consider(resolution, found);
    /* (the arguments may lie in a scratch frame below, which a candidate's
       deduction may move: copied before the first) */
    OwnedArray<TemplateArgument> written;
    if (specified)
        for (TemplateArgument argument : *specified->given)
            written.append(argument);
    if (substituted)
        for (TemplateArgument argument : *substituted)
            written.append(argument);
    CheckedSpan<const TemplateArgument> all(written.data(), written.size());
    uint32_t next = 0;
    for (auto it = found.begin(); it != found.end(); ++it) {
        auto t = (*it).as_template();
        if (!t)
            continue;
        Analysed<Optional<Function>> candidate = Optional<Function>();
        if (substituted) {
            candidate = candidates.of_written(*t, all, resolution.where());
        } else {
            uint32_t i = next++;
            if ((*specified->ends)[i] & invalid_arguments)
                continue;
            candidate =
                candidates.of(*t, explicit_of(all, *specified->ends, i));
        }
        if (!candidate)
            return candidate.failure();
        if (*candidate)
            resolution.consider(**candidate, it.entry().using_introduction());
        else
            resolution.refused_template();
    }
    return done;
}

/* [over.call.func]/3: a call of the functions `found` names */
Analysed<Expression> ExpressionRules::named_call(
    SyntaxElement callee, Location place, Name name, LookupResult found,
    bool argument_dependent, const ScratchFrame<Expression> &arguments,
    const ScratchFrame<SyntaxElement> &written,
    Optional<ExplicitArguments> specified,
    Optional<CheckedSpan<const TemplateArgument>> substituted,
    Optional<bool &> none_viable)
{
    /* [basic.lookup.argdep]/1: a class member found by unqualified lookup,
       a static one too, leaves argument-dependent lookup nothing to add */
    for (auto entry = found.begin(); entry != found.end(); ++entry) {
        Scope region = entry.entry().scope();
        if (region.is_template_parameters() && region.enclosing())
            region = *region.enclosing();
        if (auto owner = region.owner(); owner && owner->as_class())
            argument_dependent = false;
    }
    /* (the lookup's namespaces first: the scratch frames are a stack) */
    ArgumentDependentLookup dependent(context, name, found, arguments,
                                      argument_dependent);
    dependent.for_call(arguments);
    ScratchFrame<Declaration> associated(context.scratch);
    while (Optional<Declaration> d = dependent.next())
        associated.append(*d);
    OverloadResolution resolution(context, place, name, arguments);
    /* [impl.clang]: in a non-static member function of a class that none of
       them is a member of, the object is `*this`, which no non-static member
       takes: a static one is chosen */
    if (names_non_static_member(found) && names_static_member(found) &&
        this_object() && !implies_object(*found.first()))
        resolution.without_object();
    if (!specified && !substituted)
        for (Declaration d : associated)
            resolution.foresee(d);
    /* (the arguments may lie in a scratch frame, which a candidate's
       deduction may move: copied before the first) */
    OwnedArray<TemplateArgument> explicit_;
    if (substituted)
        for (TemplateArgument argument : *substituted)
            explicit_.append(argument);
    if (Checked considered = consider_found(resolution, found, arguments,
                                            specified, substituted);
        !considered)
        return considered.failure();
    CandidateFunctions candidates(context, arguments, none_value, place);
    for (Declaration d : associated) {
        if (!specified && !substituted) {
            if (Checked considered = candidates.consider(resolution, d);
                !considered)
                return considered.failure();
            continue;
        }
        auto t = d.as_template();
        if (!t)
            continue;
        Analysed<Optional<Function>> candidate = Optional<Function>();
        if (substituted)
            candidate = candidates.of_written(
                *t, {explicit_.data(), explicit_.size()}, place);
        else
            candidate =
                argument_dependent_template(*t, candidates, specified->written);
        if (!candidate)
            return candidate.failure();
        if (*candidate)
            resolution.consider(**candidate);
    }
    if (none_viable) {
        OverloadResolution::Attempt attempt(resolution);
        auto viable = resolution.any_viable(attempt);
        if (!viable)
            return viable.failure();
        *none_viable = !*viable;
        if (*none_viable)
            return Failed();
    }
    return resolved_call(resolution, callee, place, arguments, written,
                         found.naming());
}

/* [over.match.call]/1: the callee is an overload set, or the address of
   one: "the set F of functions ... Overload resolution is applied using the
   call syntax", the non-static members among them no candidates */
Analysed<Expression>
ExpressionRules::overload_set_call(SyntaxElement callee, Location place,
                                   Expression set,
                                   const ScratchFrame<Expression> &arguments,
                                   const ScratchFrame<SyntaxElement> &written)
{
    OwnedArray<TemplateArgument> specified;
    if (auto explicit_ = set.overload_arguments())
        for (TemplateArgument argument :
             context.specialization(*explicit_).arguments())
            specified.append(argument);
    OverloadResolution resolution(context, place, set.unresolved_name(),
                                  arguments);
    CandidateFunctions candidates(context, arguments);
    for (uint32_t i = 0; i < set.overload_count(); i++) {
        Optional<Function> f = set.overload(i).as_function();
        auto t = set.overload(i).as_template();
        if (t && t->pattern())
            f = t->pattern()->as_function();
        if (!f || f->is_called_on_object())
            continue;
        if (t) {
            auto candidate = candidates.of_written(
                *t, {specified.data(), specified.size()}, place);
            if (!candidate)
                return candidate.failure();
            f = *candidate;
        }
        if (f)
            resolution.consider(*f);
    }
    if (!resolution.has_candidates())
        return OverloadedAddress(context).without_target(set);
    return resolved_call(resolution, callee, place, arguments, written);
}

Analysed<Expression> ExpressionRules::resolved_call(
    OverloadResolution &resolution, SyntaxElement callee, Location place,
    const ScratchFrame<Expression> &arguments,
    const ScratchFrame<SyntaxElement> &written, Optional<Class> naming)
{
    OverloadResolution::Attempt attempt(resolution);
    auto best = resolution.best_viable_function(attempt);
    if (!best)
        return best.failure();
    /* [expr.const]/13: "An expression or conversion is an immediate
       invocation if it is a potentially-evaluated explicit or implicit
       invocation of an immediate function" */
    /* [over.call.func]/3: "overload resolution selects one of the
       non-static member functions of T, the call is ill-formed" */
    if (best->is_called_on_object())
        return context.ill_formed(place, "class.mfct.non-static",
                                  "call to non-static member function "
                                  "without an object argument");
    /* [class.access]/4: of the function chosen, as named in `naming` */
    if (naming)
        if (Checked checked = AccessRules(context).accessible(
                place, *best, *naming, resolution.chosen().introduction);
            !checked)
            return checked.failure();
    ScratchFrame<Type> parameters(context.scratch);
    for (Parameter parameter : best->parameters())
        parameters.append(parameter.type);
    ScratchFrame<Expression> converted(context.scratch);
    auto passed = pass_arguments(callee, place, parameters, arguments, written,
                                 attempt.sequences, 0, &converted, *best);
    if (!passed)
        return passed.failure();
    if (converted.size() == 1)
        if (auto same = library_identity(place, *best, converted[0])) {
            context.library_identities.append(
                {.made = same->index(), .function = best->index()});
            return *same;
        }
    /* (its definition is needed now that it is called) */
    if (is_library_identity(context, *best)) {
        if (!library_identity_signature(*best))
            return context.ill_formed(place, "impl.clang",
                                      "unsupported signature for '{}'",
                                      Declaration(*best));
        if (Checked defined = TemplateRules(context).use(*best, place);
            !defined && defined.failure().why != Failure::Diagnosed)
            return defined.failure();
    }
    Expression call = call_made(
        context, new (context) CallExpression(place, *best, converted));
    if (best->constexpr_kind() != ConstexprKind::Consteval) {
        ConstantExpressionRules(context).await_definition(call, *best);
        return call;
    }
    return ConstantExpressionRules(context).immediate(place, call, *best);
}

static bool names_base_of(Expression object)
{
    return object.kind() == ExpressionKind::Conversion &&
           object.conversion() == ConversionKind::DerivedToBase;
}

/* *this, if `object` is that or the object of a base class of it that
   qualifies the member's name ([class.mfct.non-static]/3) */
static Optional<Expression> object_of_this(Expression object)
{
    if (names_base_of(object))
        object = object.operand();
    if (object.kind() == ExpressionKind::Indirection &&
        object.operand().kind() == ExpressionKind::This)
        return object;
    return none_value;
}

/* [expr.call]/2: "For a call to a non-static member function, the postfix
   expression shall be an implicit ([class.mfct.non-static],
   [class.static]) or explicit class member access ([expr.ref]) whose
   id-expression is a function member name, or a pointer-to-member
   expression ([expr.mptr.oper]) selecting a function member; the call is
   as a member of the class object referred to by the object expression."
   The candidates are the member functions `found`, the
   implied object argument `object` ([over.call.func]/2); the call passes
   the object's address as `this` ([class.this]/1) */
Analysed<Expression> ExpressionRules::member_function_call(
    SyntaxElement callee, Location place, Name name, Expression object,
    LookupResult found, const ScratchFrame<Expression> &arguments,
    const ScratchFrame<SyntaxElement> &written, Location closing,
    Optional<SyntaxElement> specified,
    Optional<CheckedSpan<const TemplateArgument>> substituted, bool qualified,
    Optional<Class> through)
{
    ScratchFrame<SyntaxElement> items(context.scratch);
    if (specified)
        if (SyntaxElement list = syntax::unqualified_name(*specified).arguments)
            template_argument_items(list, &items);
    ScratchFrame<TemplateArgument> given(context.scratch);
    ExplicitEnds ends;
    if (Checked checked =
            explicit_arguments(place, specified, found, items, given, ends);
        !checked)
        return checked.failure();
    /* [class.temporary]/2: a temporary is materialized "when performing
       member access on a class prvalue" (the implicit object parameter
       binds the xvalue, [over.match.funcs]/5) */
    if (object.category() == ValueCategory::Prvalue && object.type().as_class())
        object = new (context) Materialize(object);
    OverloadResolution resolution(context, place, name, arguments);
    resolution.implied_object(object);
    resolution.written(closing, written);
    /* [temp.mem]/1: a member function template's candidate as any
       function template's */
    Optional<ExplicitArguments> explicit_;
    if (specified)
        explicit_ = ExplicitArguments{.given = given, .ends = ends};
    if (Checked considered = consider_found(resolution, found, arguments,
                                            explicit_, substituted);
        !considered)
        return considered.failure();
    OverloadResolution::Attempt attempt(resolution);
    auto best = resolution.best_viable_function(attempt);
    if (!best)
        return best.failure();
    if (qualified && best->is_pure())
        if (Checked defined = TemplateRules(context).define(*best); !defined)
            return defined.failure();
    /* [class.access.base]/5: named in the object's class */
    Class naming = *object.type().as_class();
    /* (a qualified name was looked up elsewhere: looked up again) */
    Optional<Declaration> introduction;
    if (!qualified)
        introduction = resolution.chosen().introduction;
    Checked accessible = AccessRules(context).accessible(place, *best, naming,
                                                         introduction, through);
    if (!accessible)
        return accessible.failure();
    ScratchFrame<Type> parameters(context.scratch);
    for (Parameter parameter : best->parameters())
        parameters.append(parameter.type);
    /* P0847R7: the object expression is the first argument */
    ScratchFrame<Expression> all(context.scratch);
    if (best->has_explicit_object()) {
        all.append(object);
        for (Expression argument : arguments)
            all.append(argument);
    }
    ScratchFrame<Expression> converted(context.scratch);
    Analysed<bool> passed = true;
    /* (the row's first sequence is the implied object's) */
    if (best->has_explicit_object())
        passed = pass_arguments(callee, place, parameters, all, written,
                                attempt.sequences, 0, &converted, *best);
    else
        passed = pass_arguments(callee, place, parameters, arguments, written,
                                attempt.sequences, 1, &converted, *best);
    if (!passed)
        return passed.failure();
    if (best->has_explicit_object()) {
        Expression call = new (context) CallExpression(place, *best, converted);
        if (best->constexpr_kind() != ConstexprKind::Consteval)
            return call;
        return ConstantExpressionRules(context).immediate(place, call, *best);
    }
    /* [class.static]/2: a static member function called through a class
       member access: "the object expression is evaluated" ([expr.ref]/2;
       a name's or *this does nothing), the call of no object */
    if (best->is_static_member()) {
        /* (a reference's name is one that a constant expression may not
           have, [expr.const]/5.12) */
        bool reference = best->constexpr_kind() != ConstexprKind::None &&
                         names_reference(context, object);
        bool plain = (object.kind() == ExpressionKind::Name && !reference) ||
                     object_of_this(object);
        Expression call =
            call_made(context, new (context) CallExpression(
                                   place, *best, converted, false, qualified));
        if (best->constexpr_kind() == ConstexprKind::Consteval) {
            auto constant =
                ConstantExpressionRules(context).immediate(place, call, *best);
            if (!constant)
                return constant.failure();
            call = *constant;
        }
        if (plain)
            return call;
        return new (context) CommaResult(place, object, call);
    }
    /* (an implied object the lambda-expression has not captured, of a set
       with static members: [expr.prim.lambda.capture]/8 captures it now) */
    if (context.active_lambda() && context.within.unevaluated == 0)
        if (auto whole = object_of_this(object)) {
            auto pointer = this_expression(place);
            if (!pointer)
                return pointer.failure();
            Expression captured =
                new (context) Indirection(place, *pointer, whole->type());
            if (names_base_of(object))
                captured = new (context)
                    BaseSubobject(captured, *object.type().as_class());
            object = captured;
        }
    /* [class.access.base]/6: the object as one of the class that names the
       function */
    if (through)
        if (Checked checked = AccessRules(context).base_accessible(
                object.where(), *through, naming);
            !checked)
            return checked.failure();
    /* [over.match.funcs]/5: the implicit object parameter of a base's
       member function is bound to the base class subobject, which is one */
    if (auto from = object.type().as_class(), to = best->object_class();
        from && to && from->derives_from(*to))
        if (Checked checked = InitializationRules(context).base_conversion(
                place, *from, *to, false);
            !checked)
            return checked.failure();
    object = to_member_class(object, *best);
    if (Checked checked =
            EnableIfRules(context).diagnose(place, *best, converted, object);
        !checked)
        return checked.failure();
    /* [class.copy.assign]/9: a trivial one named copies the bytes */
    if (best->is_defaulted() && best->is_trivial() && !best->is_virtual() &&
        SpecialMemberRules::is_copy_member(*best) &&
        !InitializationRules(context).call_measured(*best)) {
        auto made = trivial_assignment(place, object, arguments[0],
                                       (*best->parameters().begin()).type);
        if (made && made->kind() == ExpressionKind::Assignment)
            context.mark_assigning_call(*made);
        return made;
    }
    Expression pointer = new (context) AddressOf(object.where(), object);
    Expression call =
        call_made(context, new (context) MemberCall(place, *best, pointer,
                                                    converted, qualified));
    if (best->constexpr_kind() != ConstexprKind::Consteval) {
        ConstantExpressionRules(context).await_definition(call, *best);
        return call;
    }
    return ConstantExpressionRules(context).immediate(place, call, *best);
}

/* [impl.clang]: a prvalue that is neither a pointer to a function nor an
   object that may have an operator() is an error before the instantiation
   makes the call; a glvalue's type, or a named value's, is not asked until
   then */
bool ExpressionRules::never_called(Expression callee)
{
    Type type = callee.type();
    if (!callee.is_prvalue() || callee.is_type_dependent() ||
        type.is_dependent() || callee.kind() == ExpressionKind::Enumerator ||
        callee.kind() == ExpressionKind::TemplateParameterValue)
        return false;
    if (auto pointer = type.as_pointer())
        return !pointer->pointee().as_function_type();
    return type.is_arithmetic() || type.is_enumeration();
}

Failed ExpressionRules::not_a_function(Location at, Type type)
{
    return context.ill_formed(
        at, "expr.call",
        "called object type '{}' is not a function or function pointer", type);
}

/* [expr.call]/1: "For a call to a non-member function or to a static
   member function, the postfix expression shall be either an lvalue that
   refers to a function (in which case the function-to-pointer standard
   conversion is suppressed on the postfix expression), or a prvalue of
   function pointer type" */
Analysed<Expression>
ExpressionRules::call_through(PostfixOperationCall call,
                              Optional<Expression> analysed,
                              const ScratchFrame<Expression> &arguments,
                              const ScratchFrame<SyntaxElement> &written)
{
    SyntaxElement callee = call.callee();
    if (!analysed) {
        auto target = operand_of_target(callee);
        if (!target)
            return target.failure();
        /* [temp.dep.expr]/3 */
        bool dependent = false;
        for (Expression argument : arguments)
            dependent = dependent || argument.is_type_dependent() ||
                        associates_current_instantiation(argument.type());
        if (target->kind() == ExpressionKind::OverloadSet &&
            !target->is_type_dependent() && !dependent)
            return overload_set_call(callee, context.location(callee), *target,
                                     arguments, written);
        analysed = *target;
        if (dependent && target->kind() == ExpressionKind::OverloadSet)
            return dependent_call(
                context.location(call.node), *target, arguments,
                written_callee(
                    !target->overload_address() &&
                        !(syntax::without_parentheses(callee) == callee),
                    target->written_qualifier(), target->overload(0)));
    }
    /* [temp.dep.expr]/1: made at instantiation; [temp.variadic]/7: so is
       one of as many arguments as a pack has elements */
    bool dependent = analysed->is_type_dependent();
    if (never_called(*analysed))
        return not_a_function(context.location(call.parenthesis()),
                              analysed->type());
    for (Expression argument : arguments)
        dependent = dependent ||
                    (argument.kind() == ExpressionKind::Dependent &&
                     argument.dependent_form() == DependentForm::Expansion);
    if (dependent)
        return dependent_call(context.location(callee), *analysed, arguments);
    return called_value({.callee = callee,
                         .at = context.location(callee),
                         .parenthesis = context.location(call.parenthesis()),
                         .closing = context.last_location(call.node)},
                        *analysed, arguments, written);
}

/* ... `target` its value, of a call written or instantiated */
Analysed<Expression>
ExpressionRules::called_value(const CallPlace &place, Expression target,
                              const ScratchFrame<Expression> &arguments,
                              const ScratchFrame<SyntaxElement> &written)
{
    Type type = target.type();
    /* [temp.dep.expr]/1: of a type-dependent callee or argument, called at
       instantiation */
    bool dependent = target.is_type_dependent();
    for (Expression argument : arguments)
        dependent = dependent || argument.is_type_dependent();
    if (dependent && never_called(target))
        return not_a_function(place.parenthesis, type);
    if (dependent)
        return dependent_call(place.at, target, arguments);
    /* [over.call.object]: an object of class type is called by its
       operator() or a surrogate call function */
    if (type.as_class()) {
        Restore<Optional<Location>> start(
            context.within.callee_start, Optional<Location>(place.parenthesis));
        return object_call(place, target, arguments, written);
    }
    /* [expr.mptr.oper]/6: "If the result of .* or ->* is a function, then
       that result can be used only as the operand for the function call
       operator ()." */
    Optional<FunctionType> function;
    if (target.kind() == ExpressionKind::MemberPointerAccess)
        function = type.as_function_type();
    if (!function) {
        auto pointer = InitializationRules(context).pointer_value(target);
        if (!pointer)
            return pointer.failure();
        target = *pointer;
        if (auto to = target.type().as_pointer())
            function = to->pointee().as_function_type();
        /* [ext:clang_blocks] */
        else if (auto block = target.type().as_block_pointer())
            function = block->as_function_type();
    }
    if (!function)
        return not_a_function(place.parenthesis, type);
    ScratchFrame<Type> parameters(context.scratch);
    for (Type parameter : function->parameter_types())
        parameters.append(parameter);
    if (Checked counted = OverloadResolution::count_matches(
            context, place.closing, arguments.size(), written,
            parameters.size(), parameters.size(), function->is_variadic(),
            none_value);
        !counted)
        return counted.failure();
    /* (no overload resolution: each argument is classified as it is
       initialized) */
    ScratchFrame<ConversionSequence> unranked(context.scratch);
    ScratchFrame<Expression> converted(context.scratch);
    auto passed = pass_arguments(place.callee, place.at, parameters, arguments,
                                 written, unranked, 0, &converted);
    if (!passed)
        return passed.failure();
    if (Checked checked =
            call_result(context, {.type = function->return_type(),
                                  .at = place.at,
                                  .incomplete_at = place.parenthesis,
                                  .chosen = none_value});
        !checked)
        return checked.failure();
    SpecialMemberRules special(context);
    special.prepare_calls(function->return_type());
    for (Type parameter : parameters)
        special.prepare_calls(parameter);
    return call_made(context,
                     new (context) IndirectCall(place.at, target, converted));
}

/* [expr.call]/7: "When a function is called, each parameter ([dcl.fct])
   is initialized ([dcl.init], [class.copy.ctor]) with its corresponding
   argument"; /12: the rest through the ellipsis: "The lvalue-to-rvalue
   ([conv.lval]), array-to-pointer ([conv.array]), and function-to-pointer
   ([conv.func]) standard conversions are performed on the argument
   expression", then the integral promotion */
Analysed<bool> ExpressionRules::pass_arguments(
    SyntaxElement callee, Location place, const ScratchFrame<Type> &parameters,
    const ScratchFrame<Expression> &arguments,
    const ScratchFrame<SyntaxElement> &written,
    const ScratchFrame<ConversionSequence> &chosen, uint32_t first,
    ScratchFrame<Expression> *converted, Optional<Function> called)
{
    bool of_member = called && called->object_class() &&
                     !called->specialization() && !called->is_constructor() &&
                     !called->name().is_operator();
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Argument,
                  .written = callee,
                  .place = place,
                  .of_member = of_member});
    uint32_t at = 0;
    /* a refused initialization says nothing of the others'; a diagnosed one
       makes the function not viable, reported once ([over.match.viable]/4) */
    Failures failures;
    for (; at < parameters.size(); at++) {
        /* [basic.def.odr]/12.9: a class type "shall be complete if ... a
           function with a return type or argument type of type T is
           defined ... or called" */
        if (auto c = parameters[at].as_class()) {
            Location passed = place;
            if (at < arguments.size())
                passed = arguments[at].where();
            if (Checked made =
                    TemplateRules(context).complete(parameters[at], passed);
                !made)
                return made.failure();
            if (!c->is_defined())
                return context.ill_formed(place, "expr.call",
                                          "argument type '{}' is incomplete",
                                          parameters[at]);
        }
        /* (overload resolution chose it: the rest are defaulted) */
        if (at >= arguments.size()) {
            auto given = default_argument_of(*called, at, place);
            if (!given) {
                failures.add(given);
                if (context.is_trapping() || given.diagnosed())
                    return failures.failed();
                continue;
            }
            if (called->constexpr_kind() != ConstexprKind::Consteval)
                given = ConstantExpressionRules(context).default_argument_used(
                    *given);
            if (!given) {
                failures.add(given);
                if (context.is_trapping())
                    return failures.failed();
                continue;
            }
            auto value = initialization.copy_initialize(parameters[at], *given);
            if (value)
                value = SourceLocationRules(context).used_at(
                    *value, context.within.callee_start.value_or(place));
            if (!value) {
                failures.add(value);
                if (context.is_trapping() || value.diagnosed())
                    return failures.failed();
                continue;
            }
            converted->append(*value);
            continue;
        }
        /* by the sequence overload resolution chose, when it ranked them;
           else classified here, once */
        if (chosen.empty()) {
            auto value =
                initialization.copy_initialize(parameters[at], arguments[at]);
            if (!value) {
                failures.add(value);
                if (context.is_trapping() || value.diagnosed())
                    return failures.failed();
                continue;
            }
            converted->append(*value);
            continue;
        }
        auto value = initialization.convert_argument(
            parameters[at], arguments[at], chosen[first + at]);
        if (!value) {
            failures.add(value);
            if (context.is_trapping() || value.diagnosed())
                return failures.failed();
            continue;
        }
        converted->append(*value);
    }
    for (; at < arguments.size(); at++) {
        auto value = ellipsis_argument(place, arguments[at]);
        if (!value) {
            failures.add(value);
            if (context.is_trapping() || value.diagnosed())
                return failures.failed();
            continue;
        }
        converted->append(*value);
    }
    if (failures)
        return failures.failed();
    /* (a member's, with its object: by who has that) */
    if (called && !called->is_called_on_object())
        if (Checked checked =
                EnableIfRules(context).diagnose(place, *called, *converted);
            !checked)
            return checked.failure();
    return true;
}

/* [expr.call]/12: "When there is no parameter for a given argument": the
   conversions above, "An argument that has type cv std::nullptr_t is
   converted to type void*", then the integral or floating-point promotion;
   an object of class type is copied (one with an "eligible non-trivial
   copy constructor" or destructor is conditionally-supported: clang's
   error) */
Analysed<Expression> ExpressionRules::ellipsis_argument(Location place,
                                                        Expression argument)
{
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Argument,
                  .written = SyntaxElement(),
                  .place = place});
    /* (an _Atomic object passes the value read from it) */
    Type type = argument.type().loaded_type();
    if (type.is_scalar() &&
        type.fundamental_type() == FundamentalType::StdNullptrT)
        return initialization.copy_initialize(
            context.pointer_to(Type::fundamental(FundamentalType::Void)),
            argument);
    if (auto c = type.as_class()) {
        /* ([impl.clang]: nothing copies one that is not evaluated, a
           volatile one that no constructor takes too) */
        if (context.within.unevaluated)
            return argument;
        SpecialMemberRules(context).prepare_calls(type);
        /* [impl.clang]: one with a non-trivial copy or move constructor or
           destructor is an error */
        if (c->is_nontrivially_copied().value_or(true))
            return context.ill_formed(
                place, "expr.call",
                "cannot pass object of non-trivial type '{}' through variadic "
                "function; call will abort at runtime",
                type);
        return initialization.copy_initialize(type.unqualified(), argument);
    }
    if (type.is_externref())
        return context.ill_formed(place, "expr.call",
                                  "cannot pass expression of type '{}' to "
                                  "variadic function",
                                  type);
    if (type.is_void())
        return context.ill_formed(place, "expr.call",
                                  "cannot pass expression of type 'void' to "
                                  "variadic function");
    if (!type.is_arithmetic() && !type.as_pointer() && !type.as_array() &&
        !type.as_function_type() && !type.as_enumeration() &&
        !type.as_vector() && !type.as_member_pointer() && !type.as_complex() &&
        !type.as_block_pointer())
        return context.not_yet(place, "expr.call",
                               "passing this type through an ellipsis");
    auto value = initialization.pointer_value(argument);
    if (!value)
        return value.failure();
    return ConversionRules(context).promote(*value);
}

/* the function of a template's definition `f` is an instance of */
static Optional<Function> made_from(Function f)
{
    if (auto made = f.specialization()) {
        auto pattern = made->of().pattern();
        if (!pattern)
            return none_value;
        return pattern->as_function();
    }
    auto from = f.instantiated_from();
    if (!from)
        return none_value;
    return from->as_function();
}

/* [class.dtor]/15: a call that uses the default argument `made` destroys the
   parameter, whose class nothing may have completed before */
static Analysed<Expression> used_default(Context &context, Location at,
                                         Parameter parameter,
                                         Analysed<Expression> made)
{
    /* ([impl.clang]: what it calls is defined for an unevaluated call too) */
    if (made)
        TemplateRules(context).use_default(*made);
    if (made && !context.within.unevaluated) {
        context.default_argument_used(*made);
        if (auto c = parameter.type.as_class())
            context.mark_constructed(*c, at);
    }
    return made;
}

Analysed<Expression>
ExpressionRules::default_argument_of(Function called, uint32_t i, Location at)
{
    if (auto from = called.inherited_from())
        return default_argument_of(*from, i, at);
    uint32_t errors = context.errors();
    auto used = instantiated_default_argument(called, i, at);
    if (context.errors() != errors && made_from(called))
        context.note(at,
                     "in instantiation of default function argument expression "
                     "for '{}' required here",
                     Declaration(called));
    return used;
}

Analysed<Expression>
ExpressionRules::instantiated_default_argument(Function called, uint32_t i,
                                               Location at)
{
    uint32_t position = 0;
    for (Parameter parameter : called.parameters()) {
        if (position++ != i)
            continue;
        /* [class.mem]/6: an instance made while a class around its template
           was incomplete: the template's, analysed since */
        for (auto pattern = made_from(called);
             pattern && !parameter.default_argument;
             pattern = made_from(*pattern))
            for (Parameter written : pattern->parameters())
                if (written.default_argument &&
                    written.where == parameter.where)
                    return used_default(
                        context, at, parameter,
                        TemplateRules(context).function_default_argument(
                            called, called.parameters().size() - i,
                            *written.default_argument));
        /* (its analysis failed, and was reported) */
        if (parameter.default_refused)
            return Failed{Failure::Diagnosed};
        Optional<Class> of;
        if (auto owner = called.scope().owner())
            of = owner->as_class();
        if (!parameter.default_argument && of && of->is_defined() &&
            !context.argument_of)
            return Failed{Failure::Diagnosed};
        /* [impl.clang] */
        if (!parameter.default_argument && context.argument_of &&
            context.argument_of->function == called &&
            context.argument_of->parameter == i)
            return context.ill_formed(parameter.where, "dcl.fct.default",
                                      "recursive evaluation of default "
                                      "argument");
        if (!parameter.default_argument && context.argument_of && of) {
            Failed failed =
                context.ill_formed(at, "dcl.fct.default",
                                   "use of default argument to function '{}' "
                                   "that is declared later in class '{}'",
                                   called.name(), Declaration(*of));
            context.note(parameter.where, "default argument declared here");
            return failed;
        }
        if (!parameter.default_argument)
            return context.not_yet(parameter.where, "dcl.fct.default",
                                   "a default argument used before it is "
                                   "analysed");
        return used_default(context, at, parameter,
                            TemplateRules(context).function_default_argument(
                                called, called.parameters().size() - i,
                                *parameter.default_argument));
    }
    return context.not_yet(called.where(), "dcl.fct.default",
                           "this default argument");
}

/* [dcl.fct.def.delete]/2: "A program that refers to a deleted function
   implicitly or explicitly, other than to declare it, is ill-formed" (a
   call's is overload resolution's) */
Checked ExpressionRules::not_deleted(Location at, Function function)
{
    if (!function.is_deleted())
        return done;
    Failed failed = context.ill_formed(at, "dcl.fct.def.delete",
                                       "attempt to use a deleted function{}",
                                       context.deleted_text(function));
    context.note(function.where(),
                 "'{}' has been explicitly marked deleted here",
                 Declaration(function));
    return failed;
}

} // namespace cplusplus::sema

} // extern "C++"
