/*
 * context.cpp: sema's context: the model's records, and where analysis
 * is.
 */
module;

#include <algorithm>
#include <array>
#include <bit>
#include <ranges>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include <utility>
#include "common/fail.h"

module cplusplus;

import :internal;
import :context;
import :model;
import :syntax;

extern "C++" {

namespace cplusplus::sema
{

void Context::mark_lowering_nonconstant(Expression e)
{
    storage.expressions[e.index()].lowering_nonconstant = true;
}

Expression Context::satisfaction_value(Location at, Satisfaction found)
{
    Expression value = new (*this)
        LiteralExpression(at, Type::fundamental(FundamentalType::Bool),
                          holds(found), LiteralCategory::Boolean);
    if (found == Satisfaction::UnsatisfiedByAssignment)
        false_by_assignment.append(value.index());
    return value;
}

bool Context::is_false_by_assignment(Expression e) const
{
    /* (asked mostly of the last one made) */
    uint32_t i = false_by_assignment.size();
    while (i && e.index().precedes(false_by_assignment[i - 1]))
        i--;
    return i && false_by_assignment[i - 1] == e.index();
}

Optional<SpecializationIndex> Context::concept_id_of(Expression value) const
{
    uint32_t i = concept_values.size();
    while (i && value.index().precedes(concept_values[i - 1].value))
        i--;
    if (i && concept_values[i - 1].value == value.index())
        return concept_values[i - 1].asked;
    return none_value;
}

void Context::parenthesized(Expression e)
{
    uint8_t &count = storage.expressions[e.index()].parentheses;
    if (count < UINT8_MAX)
        count++;
}

void Context::braced(Expression e, uint32_t clauses)
{
    Storage::ExpressionRecord &r = storage.expressions[e.index()];
    if (clauses < UINT8_MAX && (r.kind == ExpressionKind::Construct ||
                                r.kind == ExpressionKind::Aggregate)) {
        r.payload.call.written = WrittenCast::Braced;
        r.payload.call.clauses = static_cast<uint8_t>(clauses);
    }
}

void Context::names_object(Expression set)
{
    storage.expressions[set.index()].payload.overloads.of_object = true;
}

void Context::written_as_list(Expression made, Expression list)
{
    if (in_template())
        written_lists.insert_or_assign(made.index(), list.index());
}

Optional<Expression> Context::written_list(Expression made) const
{
    auto known = written_lists.find(made.index());
    if (known == written_lists.end())
        return none_value;
    return expression(known->second);
}

void Context::constructed(Expression made, WrittenCast written,
                          CheckedSpan<const Expression> arguments)
{
    Storage::ExpressionRecord &r = storage.expressions[made.index()];
    if (r.kind != ExpressionKind::Construct &&
        r.kind != ExpressionKind::Aggregate)
        return;
    /* (a prvalue of the class itself: T(T(x)) makes no second object, and
       the model has no node for the cast around it) */
    if (arguments.size() == 1 && arguments[0].index() == made.index())
        written = WrittenCast::Implicit;
    r.payload.call.written = written;
    r.payload.call.clauses =
        static_cast<uint8_t>(std::min<size_t>(arguments.size(), UINT8_MAX));
}

/* [diff.cpp14.dcl.dcl]/3: the exception specification is part of the type
   since C++17 */
FunctionQualifiers Context::type_qualifiers(ParameterList parameters) const
{
    FunctionQualifiers made = parameters.qualifiers();
    if (!has(LanguageFeature::ExceptionSpecificationInType))
        made.non_throwing = false;
    return made;
}

Type Context::type_of(Function function)
{
    ScratchFrame<Type> types(scratch);
    ParameterList parameters = function.parameters();
    for (Parameter parameter : parameters)
        types.append(parameter.type.unqualified());
    Type made = Type::function_of(storage, function.return_type(), types.span(),
                                  type_qualifiers(parameters));
    parameters_written(parameters, made, WrittenApart::Declared);
    return made;
}

void Context::parameters_written(ParameterList list, Type function,
                                 WrittenApart where)
{
    if (!microsoft_layout())
        return;
    bool found = false;
    for (Parameter parameter : list) {
        CvQualifiers cv = parameter.type.qualifiers();
        bool pointer =
            parameter.type.as_pointer() || parameter.type.as_member_pointer();
        found = found || parameter.adjustment == ParameterAdjustment::Array ||
                (pointer && (cv.const_ || cv.volatile_ || cv.restrict_));
    }
    if (!found)
        return;
    auto at = apart.try_emplace(*function.stored().compound_record(), where);
    if (where == WrittenApart::Type)
        at.first->second = where;
}

bool Context::written_apart(FunctionType function) const
{
    auto found = apart.find(*function.type().stored().compound_record());
    return found != apart.end() && found->second == WrittenApart::Type;
}

void Context::parameters_written_apart(FunctionType function)
{
    apart.insert_or_assign(*function.type().stored().compound_record(),
                           WrittenApart::Type);
}

void Context::written_as(FunctionType pattern, FunctionType built)
{
    auto found = apart.find(*pattern.type().stored().compound_record());
    if (found == apart.end())
        return;
    WrittenApart where = found->second;
    if (where == WrittenApart::Type)
        parameters_written_apart(built);
    else
        (void)apart.try_emplace(*built.type().stored().compound_record(),
                                where);
}

void Context::keeps_written_parameters(Type type)
{
    if (apart.empty())
        return;
    Optional<Type> inner;
    if (auto pointer = type.as_pointer())
        inner = pointer->pointee();
    else if (auto reference = type.as_reference())
        inner = reference->referred();
    else if (auto array = type.as_array())
        inner = array->element();
    else if (auto member = type.as_member_pointer())
        inner = member->member_type();
    if (inner) {
        keeps_written_parameters(*inner);
        return;
    }
    auto function = type.as_function_type();
    if (!function)
        return;
    if (apart.contains(*type.stored().compound_record()))
        parameters_written_apart(*function);
    keeps_written_parameters(function->return_type());
    for (Type parameter : function->parameter_types())
        keeps_written_parameters(parameter);
}

void Context::declaration_analysed()
{
    if (syntax_release && analysed_declaration.is_node())
        (*syntax_release).release_through(analysed_declaration.index());
    analysed_declaration = SyntaxElement();
    if (storage.watch)
        (*storage.watch).analyses(UINT32_MAX);
}

SyntaxElement Context::kept_syntax(SyntaxElement written, bool declaration)
{
    if (!syntax_release || !written.is_node())
        return written;
    NodeIndex kept = (*syntax_release).keep(written.index(), declaration);
    return {SyntaxRef(kept)};
}

Optional<SyntaxElement> Context::kept_declaration(Location where) const
{
    auto kept = kept_declarations.find(SourceReader::number(where));
    if (kept == kept_declarations.end())
        return none_value;
    return kept->second.written;
}

void Context::keep_declaration(Location where, SyntaxElement written,
                               bool definition)
{
    (void)kept_declarations.try_emplace(
        SourceReader::number(where),
        KeptDeclaration{.written = written,
                        .next = storage.declarations.next(),
                        .definition = definition});
}

void Context::keep_redeclaration(Function declared, SyntaxElement written,
                                 bool definition)
{
    auto first = kept_declarations.find(SourceReader::number(declared.where()));
    if (first == kept_declarations.end())
        return;
    redeclarations.append({.kept = {.written = written,
                                    .next = storage.declarations.next(),
                                    .definition = definition},
                           .earlier = first->second.later,
                           .member_of = declared.member_of()});
    first->second.later = redeclarations.size();
}

void Context::specialization_made(Function made)
{
    if (redeclarations.empty() || !body_instantiated)
        return;
    auto named = kept_declarations.find(SourceReader::number(made.where()));
    if (named == kept_declarations.end() || !named->second.later)
        return;
    /* where the body that names it was defined */
    auto defined = kept_declarations.find(
        SourceReader::number(body_instantiated->where()));
    if (defined == kept_declarations.end())
        return;
    const KeptDeclaration *at = &defined->second;
    for (uint32_t later = at->later; later && !at->definition;
         later = redeclarations[later - 1].earlier)
        at = &redeclarations[later - 1].kept;
    if (at->definition)
        (void)named_before.try_emplace(made.index(), at->next);
}

Optional<SyntaxElement> Context::kept_declaration_of(Function function) const
{
    auto kept = kept_declarations.find(SourceReader::number(function.where()));
    if (kept == kept_declarations.end())
        return none_value;
    DeclarationIndex made = function.index();
    if (auto named = kept_in(named_before, made))
        made = *named;
    for (uint32_t later = kept->second.later; later;
         later = redeclarations[later - 1].earlier)
        if (!made.precedes(redeclarations[later - 1].kept.next) &&
            redeclarations[later - 1].member_of == function.member_of())
            return redeclarations[later - 1].kept.written;
    return kept->second.written;
}

Optional<Location> Context::open_definition(Function f) const
{
    for (size_t i = open_definitions.size(); i-- > 0;)
        if (open_definitions[i].function == f)
            return location(open_definitions[i].body);
    return none_value;
}

void *Context::node_slot()
{
    void *slot = node_slots[next_node_slot].data();
    next_node_slot = (next_node_slot + 1) % node_slots.size();
    return slot;
}

const char *Context::WatchedText::file(uint32_t token) const
{
    if (auto path = context.prefix_file(TokenIndex(token)))
        return *path;
    return {};
}

uint64_t Context::WatchedText::section(uint32_t token) const
{
    return context.prefix_section(TokenIndex(token));
}

uint64_t Context::WatchedText::reached(uint64_t section) const
{
    return context.prefix_order(section);
}

bool Context::WatchedText::may_count(uint32_t with, PrefixEntity one) const
{
    if (!with || one.number == UINT64_MAX)
        return true;
    const Declaration declared = context.declaration(
        context.storage.declarations.told(static_cast<uint32_t>(one.number)));
    context.aside(true);
    const bool may =
        context.may_match(declared, context.searches_with[with - 1]);
    context.aside(false);
    return may;
}

uint32_t Context::searched_with(const SearchedWith &operands)
{
    auto [number, is_new] =
        searched_numbers.try_emplace(operands, searches_with.size() + 1);
    if (is_new)
        searches_with.append(operands);
    return number->second;
}

Context::Searching Context::searching_beyond()
{
    Searching beyond = searching;
    if (beyond.with) {
        SearchedWith operands = searches_with[beyond.with - 1];
        operands.ends = none_value;
        beyond.with = searched_with(operands);
    }
    return beyond;
}

/* the declaration in the text that `d` is made of */
static Declaration written_origin(Declaration d)
{
    d = d.made_from();
    if (auto f = d.as_function())
        if (auto made = f->specialization())
            return Declaration(made->of()).made_from();
    if (auto v = d.as_variable())
        if (auto made = v->specialization())
            return Declaration(made->of()).made_from();
    return d;
}

KeptAnswer::KeptAnswer(const Context &context) : watch(context.watch())
{
    if (watch)
        (*watch).answer_begins();
}

KeptAnswer::~KeptAnswer()
{
    if (watch)
        (*watch).answer_ends(kept);
}

JudgedCandidate::JudgedCandidate(const Context &context, Declaration candidate)
    : watch(context.watch())
{
    if (watch)
        (*watch).candidate_begins(written_origin(candidate).watched());
}

JudgedCandidate::~JudgedCandidate()
{
    if (watch)
        (*watch).candidate_ends();
}

void Context::lacks(PrefixSearched searched) const
{
    /* (at the end of the unit every declaration is there:
       Analysis::leading_declarations; finds_since.  What a template looks
       up as at its definition is not) */
    Searching as;
    if (searching.depth == instantiation_depth)
        as = searching;
    uint32_t from = as.from;
    if (waiting_body)
        from = waiting_body->token;
    if (!storage.watch || (early_definitions && from == UINT32_MAX))
        return;
    searched.with = as.with;
    (*storage.watch).lacks(searched, from);
}

void Context::searches(Scope region, Name name) const
{
    if (region.kind() == ScopeKind::Namespace)
        lacks({.kind = PrefixSearched::Kind::Name,
               .of = region.index().hashed(),
               .name = name.hashed()});
}

void Context::searches_directives(Scope region) const
{
    if (region.kind() == ScopeKind::Namespace)
        lacks({.kind = PrefixSearched::Kind::Directives,
               .of = region.index().hashed()});
}

void Context::tell_use(Declaration used) const
{
    /* [basic.stc.dynamic]/2: these "are implicitly declared in global
       scope in each translation unit of a program": the unit has them
       whatever file declares them */
    /* (and a compiler's builtin, made where it is first called) */
    if (auto f = used.as_function();
        f &&
        (f->is_implicitly_declared_allocation() || f->builtin_descriptor()))
        return;
    const Declaration origin = written_origin(used);
    PrefixEntity entity = used.watched();
    /* (a variable template's specialization has the place that first named
       it, which may be any file's) */
    if (auto v = used.as_variable();
        v && v->specialization() && v->explicitly() != Explicitly::Specialized)
        entity.token = origin.watched().token;
    (*storage.watch).uses(entity);
    if (origin != used)
        (*storage.watch).uses(origin.watched());
}

OwnedArray<Declaration> Context::in_unit_order(Scope region) const
{
    OwnedArray<Declaration> made;
    /* (the unit declares the class, and what it does not read defines it) */
    if (storage.watch && region.kind() == ScopeKind::Class)
        if (auto owner = region.owner())
            if (auto c = owner->as_class(); c && is_beyond_unit(*c))
                return made;
    for (Declaration d : region)
        made.append(d);
    if (!storage.watch || region.kind() != ScopeKind::Namespace)
        return made;
    OwnedArray<PrefixEntity> entities;
    for (Declaration d : made)
        entities.append(d.watched());
    OwnedArray<uint32_t> order;
    order.resize_zeroed(made.size());
    uint32_t count =
        (*storage.watch).unit_order(entities.data(), made.size(), order.data());
    OwnedArray<Declaration> ordered;
    for (uint32_t i = 0; i < count; i++)
        ordered.append(made[order[i]]);
    return ordered;
}

OwnedArray<Context::FileAssembly> Context::assemblies_in_unit_order() const
{
    OwnedArray<FileAssembly> ordered;
    for (const FileAssembly &assembly : file_assemblies) {
        if (is_beyond_unit(assembly.where))
            continue;
        ordered.append(assembly);
        for (uint32_t i = ordered.size() - 1;
             i && precedes(ordered[i].where, ordered[i - 1].where); i--)
            std::swap(ordered[i], ordered[i - 1]);
    }
    return ordered;
}

void Context::lowering_begins()
{
    if (!storage.watch)
        return;
    /* (one that only files beyond the unit ask gives its symbols none) */
    visibility_asked = false;
    for (Location at : visibility_places)
        if (!is_beyond_unit(at)) {
            visibility_asked = true;
            break;
        }
    explicit_order.resize_zeroed(explicit_instantiation_count());
    (*storage.watch).lowers(explicit_order.size(), explicit_order.data());
    /* (one named by its place and signature needs no number) */
    for (uint32_t i = 0; i < leading_early; i++) {
        NamedEarly early = named_early.begin()[i];
        if (!closure_numbered(
                *declaration(early.closure).as_class()->closure()))
            (*storage.watch).order_unknown(early.at.token_number());
    }
}

/* [basic.lookup]: what a lookup finds the unit's declarations depend on,
   but for functions, of which the one called is told (append); a
   using-declaration that brings one, too (of a function named in no call:
   uses_brought) */
void Context::uses(const LookupResult &found) const
{
    if (!storage.watch)
        return;
    for (auto it = found.begin(); it != found.end(); ++it) {
        if (!it.entry().is_using())
            continue;
        const DeclarationIndex by = it.entry().introduction().index();
        if (!brought_by.contains(by))
            brought.append({.function = (*it).index(), .by = by});
    }
    for (auto it = found.begin(); it != found.end(); ++it)
        if (it.entry().is_using())
            (void)brought_by.insert(it.entry().introduction().index());
    if (instantiation_depth)
        return;
    for (auto it = found.begin(); it != found.end(); ++it) {
        Declaration d = *it;
        if (d.as_function())
            return;
        if (auto t = d.as_template();
            t && t->templated() == DeclarationKind::Function)
            return;
        /* (a namespace alias too) */
        if (it.entry().is_using())
            uses(it.entry().introduction());
        uses(d);
    }
}

void Context::uses_brought(Declaration named) const
{
    if (!storage.watch)
        return;
    for (const Brought &entry : brought)
        if (entry.function == named.index())
            uses(declaration(entry.by));
}

bool Context::may_convert(Class from, Optional<Class> to) const
{
    if (!from.is_defined() || Declaration(from).is_pattern())
        return true;
    for (Declaration d :
         lookup_in(from.members(), Name::conversion_function())) {
        auto f = d.as_function();
        if (!f)
            return true;
        if (f->is_explicit())
            continue;
        if (!to)
            return true;
        const Type made = f->return_type().without_reference();
        const auto c = made.as_class();
        if (made.is_dependent() || (c && may_be_derived(*c, *to)))
            return true;
    }
    bool may = false;
    for (BaseClass base : from.bases())
        may = may || may_convert(base.base, to);
    return may;
}

bool Context::may_derive_from(Class derived, Template of) const
{
    if (!derived.is_defined())
        return true;
    if (auto made = derived.specialization();
        made && Declaration(made->of()) == Declaration(of))
        return true;
    bool may = false;
    for (BaseClass base : derived.bases())
        may = may || may_derive_from(base.base, of);
    return may;
}

bool Context::is_deduced(Type type, uint32_t specified) const
{
    type = bound_type(type.stored());
    if (auto parameter = type.as_template_parameter())
        return parameter->index >= specified;
    if (auto pointer = type.as_pointer())
        return is_deduced(pointer->pointee(), specified);
    if (auto reference = type.as_reference())
        return is_deduced(reference->referred(), specified);
    if (auto array = type.as_array())
        return is_deduced(array->element(), specified);
    if (auto function = type.as_function_type())
        return is_deduced(function->return_type(), specified);
    if (auto named = type.as_dependent_specialization())
        return is_deduced(specialization(*named), specified);
    return false;
}

bool Context::is_deduced(Specialization named, uint32_t specified) const
{
    bool deduced = false;
    for (TemplateArgument argument : named.arguments()) {
        if (argument.kind == TemplateArgumentKind::Type)
            deduced =
                deduced || is_deduced(bound_type(argument.type), specified);
        if (argument.kind == TemplateArgumentKind::Pack)
            deduced = deduced || is_deduced(elements(argument), specified);
    }
    return deduced;
}

/* [temp.deduct.call]/4: X<T> is deduced from an X or a class derived from
   one; no conversion makes one of anything else.  (X<int>, or X of what is
   not deduced, is converted to as any class: [temp.arg.explicit]/7) */
bool Context::may_deduce(Specialization to, Type from, uint32_t specified) const
{
    if (to.of().parameter_position())
        return true;
    const bool deduced = is_deduced(to, specified);
    if (!deduced || from.is_dependent())
        return true;
    if (from.as_array())
        return false;
    auto passed = from.as_class();
    return passed && may_derive_from(*passed, to.of());
}

bool Context::may_be_derived(Class derived, Class base) const
{
    if (!derived.is_defined() || Declaration(derived) == Declaration(base))
        return true;
    bool may = false;
    for (BaseClass each : derived.bases())
        may = may || may_be_derived(each.base, base);
    return may;
}

bool Context::may_be_made(Class to, Type from) const
{
    if (!to.is_defined() || Declaration(to).is_pattern() ||
        to.inherits_constructors())
        return true;
    for (Declaration d :
         lookup_in(to.members(), Name::constructor_of(to.name()))) {
        auto f = d.as_function();
        if (!f)
            return true;
        if (f->is_explicit())
            continue;
        if (f->parameters().empty()) {
            if (f->parameters().variadic())
                return true;
            continue;
        }
        const Parameter first = *f->parameters().begin();
        if (first.type.as_pack_expansion() || may_pass(first.type, from))
            return true;
    }
    return false;
}

bool Context::may_point(Type from, Type to, uint32_t specified) const
{
    for (Type type : {from, to})
        if (type.as_array() || type.as_function_type() || type.as_pointer())
            return true;
    from = from.unqualified();
    to = to.unqualified();
    if (auto of = to.as_dependent_specialization())
        return may_deduce(specialization(*of), from, specified);
    if (from.is_dependent() || to.is_dependent() || to.is_void() || from == to)
        return true;
    const auto derived = from.as_class();
    const auto base = to.as_class();
    return derived && base && may_be_derived(*derived, *base);
}

bool Context::may_pass(Type to, Type from) const
{
    const auto passed = from.as_class();
    if (!passed || to.is_dependent())
        return may_take(to, from, 0);
    const auto c = to.without_reference().as_class();
    return c && may_be_derived(*passed, *c);
}

bool Context::is_of_enumeration(Type parameter, const SearchedWith &with) const
{
    parameter = parameter.without_reference();
    if (parameter.is_dependent())
        return true;
    if (!parameter.is_enumeration())
        return false;
    for (const Optional<StoredType> &operand : with.operands) {
        if (!operand)
            continue;
        const Type type = bound_type(*operand).without_reference();
        if (type.is_enumeration() &&
            type.unqualified() == parameter.unqualified())
            return true;
    }
    return false;
}

bool Context::may_take(Type to, Type from, uint32_t specified) const
{
    if (auto reference = to.as_reference())
        to = reference->referred();
    if (to.as_array())
        return true;
    to = to.unqualified();
    if (auto of = to.as_dependent_specialization())
        return may_deduce(specialization(*of), from, specified);
    const auto passed = from.as_class();
    /* [temp.deduct.call]/4: nor is a pointer deduced from a class */
    if (passed && to.as_pointer() && is_deduced(to, specified))
        return false;
    Optional<Type> pointed;
    if (auto array = from.as_array())
        pointed = array->element();
    else if (auto pointer = from.as_pointer())
        pointed = pointer->pointee();
    if (auto pointer = to.as_pointer(); pointed && pointer)
        return may_point(*pointed, pointer->pointee(), specified);
    if (to.is_dependent())
        return true;
    /* ([conv.bool]) */
    if (pointed && to.is_arithmetic())
        return to.fundamental_type() == FundamentalType::Bool;
    if (auto c = to.as_class())
        return passed &&
               (may_be_derived(*passed, *c) || may_convert(*passed, *c));
    if (passed && may_convert(*passed))
        return true;
    if (to.is_enumeration())
        return to == from;
    return !passed;
}

bool Context::may_match(Type to, Optional<StoredType> operand,
                        uint32_t specified) const
{
    if (!operand)
        return true;
    Type from = bound_type(*operand);
    if (from.is_dependent())
        return true;
    from = from.without_reference();
    if (!from.as_array())
        from = from.unqualified();
    if (may_take(to, from, specified))
        return true;
    if (auto reference = to.as_reference())
        to = reference->referred();
    auto c = to.as_class();
    return c && may_be_made(*c, from);
}

uint32_t Context::may_specialize(Specialization wanted,
                                 const SearchedWith &with, uint32_t i) const
{
    for (TemplateArgument to : wanted.arguments()) {
        if (i >= with.operands.size() || to.expansion)
            return UINT32_MAX - 1;
        if (to.kind == TemplateArgumentKind::Pack) {
            i = may_specialize(elements(to), with, i);
            if (i >= with.operands.size())
                return i;
            continue;
        }
        const auto given = with.operands[i++];
        if (!given || to.kind != TemplateArgumentKind::Type)
            continue;
        const Type from = bound_type(*given);
        const Type type = bound_type(to.type);
        if (from.is_dependent())
            continue;
        if (!type.is_dependent()) {
            if (!(type == from))
                return UINT32_MAX;
            continue;
        }
        const auto template_id = type.as_dependent_specialization();
        if (!template_id || type.is_const() || type.is_volatile())
            continue;
        const Template named = specialization(*template_id).of();
        if (named.parameter_position() ||
            named.templated() != DeclarationKind::Class)
            continue;
        const auto c = from.as_class();
        const auto made = c ? c->specialization() : none_value;
        if (!made || !(Declaration(made->of()) == Declaration(named)))
            return UINT32_MAX;
    }
    return i;
}

void Context::searched_argument(TemplateArgument argument,
                                SearchedWith &with) const
{
    if (argument.kind == TemplateArgumentKind::Pack) {
        for (TemplateArgument element : elements(argument).arguments())
            searched_argument(element, with);
        return;
    }
    if (with.count == with.operands.size())
        return;
    if (argument.kind == TemplateArgumentKind::Type && !argument.expansion)
        with.operands[with.count] = argument.type;
    with.count++;
}

bool Context::may_match(Declaration function, const SearchedWith &with) const
{
    auto f = function.as_function();
    if (auto t = function.as_template()) {
        if (auto partial = t->partial_of()) {
            auto of = partial->as_dependent_specialization();
            return !of ||
                   may_specialize(specialization(*of), with, 0) != UINT32_MAX;
        }
        if (t->pattern())
            f = t->pattern()->as_function();
    }
    if (!f)
        return true;
    if (with.waits)
        return false;
    if (with.ends && !(function.scope().index() == *with.ends))
        return true;
    if (with.is_usual) {
        /* [basic.stc.dynamic.deallocation]/3 */
        bool usual = true;
        bool is_first = true;
        for (Parameter parameter : f->parameters()) {
            usual = usual && (is_first || parameter.type.is_arithmetic() ||
                              parameter.type.is_enumeration());
            is_first = false;
        }
        return usual;
    }
    if (!with.count && !with.is_call)
        return true;
    ParameterList parameters = f->parameters();
    bool takes_more = parameters.variadic();
    for (Parameter parameter : parameters)
        takes_more = takes_more || parameter.type.as_pack_expansion();
    if (takes_more)
        return true;
    if (parameters.size() < with.count)
        return false;
    /* [over.inc]/1: the second of a postfix ++ or -- */
    if (parameters.size() != with.count && !with.is_call)
        return with.count == 1 && parameters.size() == 2 &&
               (function.name() ==
                    Name::operator_of(PreprocessingOpOrPunc::PlusPlus) ||
                function.name() ==
                    Name::operator_of(PreprocessingOpOrPunc::MinusMinus));
    const uint32_t known = std::min<uint32_t>(with.count, 2);
    /* [over.match.oper]/3.2: "if no operand has a class type, only those
       non-member functions in the lookup set that have a first parameter of
       type T1 or “reference to cv T1”, when T1 is an enumeration type, or (if
       there is a right operand) a second parameter of type T2 or “reference
       to cv T2”, when T2 is an enumeration type, are candidate functions." */
    bool is_candidate = with.is_call;
    for (uint32_t k = 0; k < known && !is_candidate; k++) {
        is_candidate = !with.operands[k];
        if (is_candidate)
            break;
        const Type operand = bound_type(*with.operands[k]);
        is_candidate =
            operand.is_dependent() || operand.without_reference().as_class();
    }
    for (Parameter parameter : parameters)
        is_candidate = is_candidate || is_of_enumeration(parameter.type, with);
    if (!is_candidate)
        return false;
    bool in_order = true;
    /* [over.match.oper]/3.4: "a synthesized candidate, with the order of the
       two parameters reversed", is of == and <=> alone */
    bool reversed = !with.is_call && with.count == 2 &&
                    (function.name() ==
                         Name::operator_of(PreprocessingOpOrPunc::EqualEqual) ||
                     function.name() ==
                         Name::operator_of(PreprocessingOpOrPunc::Spaceship));
    uint32_t i = 0;
    for (Parameter parameter : parameters) {
        if (i >= with.count && !parameter.has_default)
            return false;
        if (i >= known) {
            i++;
            continue;
        }
        in_order = in_order &&
                   may_match(parameter.type, with.operands[i], with.specified);
        reversed =
            reversed && may_match(parameter.type, with.operands[1 - i], 0);
        i++;
    }
    return in_order || reversed;
}

/* the operator function may be viable for the operands: not one of another
   number of parameters, nor of an enumeration that an operand neither is of
   nor converts to ([over.best.ics]), nor of a class template's
   specializations when an operand is of none */
bool Context::may_take(Function function, const Hiding &by) const
{
    if (!by.operands[0])
        return true;
    ParameterList parameters = function.parameters();
    if (parameters.size() != 1 + uint32_t{by.operands[1].has_value()})
        return false;
    uint32_t i = 0;
    for (Parameter parameter : parameters) {
        Type to = parameter.type;
        if (auto reference = to.as_reference())
            to = reference->referred();
        if (!to.as_array())
            to = to.unqualified();
        const Type passed = bound_type(*by.operands[i++]);
        if (auto of = to.as_dependent_specialization();
            of && !may_deduce(specialization(*of), passed))
            return false;
        if (!to.is_enumeration() || passed.is_dependent())
            continue;
        if (passed.as_array())
            return false;
        if (to == passed.unqualified())
            continue;
        auto converted = passed.as_class();
        if (!converted || !may_convert(*converted))
            return false;
    }
    return true;
}

/* what a lookup finds that searches the scope, unless it is in `known`: in
   it and its inline namespaces, and (`nominated`) in what they nominate.
   [namespace.udir]/2: to an unqualified lookup a namespace nominated in one
   that encloses it is as that one's own, and not hidden */
void Context::found_in(Scope region, const Hiding &by, bool nominated,
                       IndexSet<ScopeIndex> &known,
                       OwnedArray<PrefixEntity> &out) const
{
    bool together = false;
    if (nominated && by.unqualified)
        for (Optional<Scope> at = region; at; at = at->enclosing())
            together = together || at->index() == by.region;
    if (known.insert(region.index()) && !together) {
        LookupResult found = declared_in(region, by.name);
        for (auto it = found.begin(); it != found.end(); ++it) {
            auto f = (*it).as_function();
            if (auto t = (*it).as_template(); t && t->pattern())
                f = t->pattern()->as_function();
            if (!f || may_take(*f, by))
                out.append(it.entry().introduction().watched());
        }
    }
    for (auto cursor = region.first_directive(); cursor && nominated;) {
        Scope named = next_directive(cursor).members();
        if (!known.contains(named.index()))
            found_in(named, by, true, known, out);
    }
    for (auto inner = region.first_inline_namespace(); inner;
         inner = inner->next_inline())
        found_in(inner->members(), by, nominated, known, out);
}

void Context::uses_as_hiding(const LookupResult &found, const Hiding &by,
                             Location at)
{
    /* (a class's members, its bases' too, are its definition's, which the unit
       is to have) */
    if (!storage.watch || found.empty() ||
        Scope(storage, by.region).kind() != ScopeKind::Namespace)
        return;
    /* (a name was looked up where the template wrote it, an operator is now
       that its operands have types) */
    uint32_t from = UINT32_MAX;
    if (instantiation_depth && !by.operands[0])
        return;
    if (instantiation_depth)
        from = at.token_number();
    for (Declaration d : found) {
        auto t = d.as_template();
        if (!d.as_function() &&
            !(t && t->templated() == DeclarationKind::Function))
            return;
    }
    auto [number, is_new] = hiding_numbers.try_emplace(by, hidings.size());
    if (is_new)
        hidings.append(by);
    const Declaration first = found.begin().entry().introduction();
    /* (the unit's own lookup sees what is there now) */
    if (early_end) {
        if (!first.index().precedes(*early_end))
            return;
        tell_end(number->second);
    }
    (*storage.watch).uses_end(number->second, first.watched().token, from);
}

void Context::tell_end(uint32_t number) const
{
    const Hiding &by = hidings[number];
    const Scope region = {storage, by.region};
    Hiding ending = by;
    ending.operands = {};
    OwnedArray<PrefixEntity> at;
    OwnedArray<PrefixEntity> hidden;
    IndexSet<ScopeIndex> known;
    aside(true);
    found_in(region, ending, false, known, at);
    found_in(region, by, true, known, hidden);
    if (by.unqualified)
        for (auto outer = region.enclosing(); outer; outer = outer->enclosing())
            found_in(*outer, by, true, known, hidden);
    aside(false);
    if (!hidden.empty())
        (*storage.watch)
            .ends(number, {.first = at.data(), .count = at.size()},
                  {.first = hidden.data(), .count = hidden.size()});
}

void Context::names_path(Expression literal, SourceLocation at)
{
    if (storage.watch)
        storage.path_strings.insert_or_assign(literal.string_units().first, at);
}

void Context::paths_settled() const
{
    for (uint32_t first : storage.path_strings_read)
        (void)named_position(storage.path_strings.find(first)->second);
}

void Context::hidings_settled() const
{
    for (uint32_t i = 0; i < hidings.size(); i++)
        tell_end(i);
}

/* whether something may know the value of `e`, an operand: not of a call, an
   object or a variable that is not const ([expr.const]) */
static bool may_have_value(Expression e)
{
    while (e.kind() == ExpressionKind::Conversion)
        e = e.operand();
    if (e.kind() == ExpressionKind::Call ||
        e.kind() == ExpressionKind::MemberCall)
        return false;
    if (e.kind() != ExpressionKind::LvalueToRvalue)
        return true;
    Expression glvalue = e.operand();
    if (glvalue.kind() != ExpressionKind::Name)
        return false;
    Type type = glvalue.type();
    return type.is_const() || !(type.is_integral() || type.as_pointer());
}

/* whether the operation has a value, or a fault of its right operand's alone,
   to warn of (InitializationRules::warn_operations) */
static bool may_warn(const Storage &storage,
                     const Storage::ExpressionRecord &record)
{
    if (record.kind == ExpressionKind::Unary)
        return may_have_value(
            {storage,
             record.of(ExpressionKind::Unary).unary_operation.operand});
    if (record.kind != ExpressionKind::Binary)
        return false;
    const auto &binary = record.of(ExpressionKind::Binary).binary;
    if (!may_have_value({storage, binary.right}))
        return false;
    return binary.op == BinaryOperator::Divide ||
           binary.op == BinaryOperator::Remainder ||
           binary.op == BinaryOperator::ShiftLeft ||
           binary.op == BinaryOperator::ShiftRight ||
           may_have_value({storage, binary.left});
}

Expression Context::append(const Storage::ExpressionRecord &record)
{
    if (storage.watch) [[unlikely]]
        if (auto named = expression_shape(record).declaration)
            uses(declaration(*named));
    /* how many operators that may be warned of were applied (binary_count) */
    if ((record.kind == ExpressionKind::Binary ||
         record.kind == ExpressionKind::Unary) &&
        may_warn(storage, record))
        binaries++;
    return {storage, storage.expressions.append(record)};
}

void Context::give_back(Expression read)
{
    if (storage.expressions.following(read.index()) ==
        storage.expressions.next())
        storage.expressions.truncate(read.index());
}

Run<ExpressionIndex> Context::listed(CheckedSpan<const Expression> expressions)
{
    Run<ExpressionIndex> run{.first = storage.expression_lists.next(),
                             .count = expressions.size()};
    for (Expression e : expressions)
        storage.expression_lists.append(e.index());
    return run;
}

Run<StoredType> Context::listed(CheckedSpan<const Type> types)
{
    Run<StoredType> run{.first = storage.listed_types.next(),
                        .count = types.size()};
    for (Type type : types)
        storage.listed_types.append(type.stored());
    return run;
}

TypeTraitIndex Context::asked(TypeTraitKind trait,
                              CheckedSpan<const Type> arguments,
                              Optional<Expression> operand)
{
    Optional<ExpressionIndex> held;
    if (operand)
        held = operand->index();
    return storage.type_traits.append(
        {.arguments = listed(arguments), .trait = trait, .operand = held});
}

void *StagedNode::operator new(size_t size, Context &context)
{
    /* (the largest node: a slot holds it) */
    check_element(size <= 64);
    (void)size;
    /* a header of 16 bytes holds the context, the node follows it */
    auto *slot = static_cast<unsigned char *>(context.node_slot());
    Context *made = &context;
    memcpy(slot, &made, sizeof made);
    return slot + 16;
}

Context *StagedNode::header_context(const void *node)
{
    Context *made{};
    /* the node's storage is a slot after its header */
    memcpy(&made, static_cast<const unsigned char *>(node) - 16, sizeof made);
    return made;
}

Statement::Statement(const StatementNode *made)
    : Statement(made->context->append(made->record))
{
}

Expression::Expression(const ExpressionNode *made)
    : Expression(made->context->append(made->record))
{
}

/* [expr.call]/14: "A function call is an lvalue if the result type is an
   lvalue reference type or an rvalue reference to function type, an
   xvalue if the result type is an rvalue reference to object type, and a
   prvalue otherwise", the type
   adjusted to T ([expr.type]/1); [expr.type]/2: "If a prvalue initially
   has the type cv T, where T is a cv-unqualified non-class, non-array
   type, the type of the expression is adjusted to T" (a class's cv
   stays) */
void ExpressionNode::returns(Type result)
{
    ValueCategory category = ValueCategory::Prvalue;
    if (auto reference = result.as_reference()) {
        category = ValueCategory::Xvalue;
        if (reference->is_lvalue() || reference->referred().as_function_type())
            category = ValueCategory::Lvalue;
        result = reference->referred();
    } else if (!result.as_class() && !result.as_array()) {
        /* (an array is no result: the call is in error) */
        result = result.unqualified();
    }
    record.type = result.stored();
    record.category = category;
}

LvalueToRvalue::LvalueToRvalue(Expression glvalue)
    : ExpressionNode(glvalue.where(), glvalue.type().loaded_type(),
                     ValueCategory::Prvalue, ExpressionKind::LvalueToRvalue,
                     {.lvalue_to_rvalue = {.glvalue = glvalue.index()}})
{
    /* [expr.ass]/5: "A simple assignment whose left operand is of a
       volatile-qualified type is deprecated ([depr.volatile.type]) unless
       the (possibly parenthesized) assignment is a discarded-value
       expression or an unevaluated operand" (clang warns of its value
       read, at the assignment) */
    if (glvalue.kind() == ExpressionKind::Assignment &&
        !glvalue.compound_operator() && glvalue.type().is_volatile())
        made_in().warning(
            glvalue.assigned_object().where(), "deprecated-volatile",
            "use of result of assignment to object of volatile-qualified "
            "type '{}' is deprecated",
            glvalue.type());
}

Statement Context::append(const Storage::StatementRecord &record)
{
    return {storage, storage.statements.append(record)};
}

Run<StatementIndex> Context::listed(CheckedSpan<const Statement> statements)
{
    return list(storage.statement_lists, statements);
}

Run<DeclarationIndex> Context::listed(CheckedSpan<const Variable> variables)
{
    return list(storage.variable_lists, variables);
}

Run<DeclarationIndex>
Context::listed(CheckedSpan<const Declaration> declarations)
{
    return list(storage.variable_lists, declarations);
}

void Context::initialize_variable(Variable variable, Expression initializer)
{
    Storage::DeclarationRecord &d = storage.declarations[variable.index()];
    Storage::VariableRecord &record =
        storage.variables[d.detail.variable_record()];
    record.initializer = initializer.index();
    record.names_itself = record.referenced;
    if ((variable.is_potentially_constant() ||
         variable.type().as_reference()) &&
        variable.scope().is_templated() && initializer.is_value_dependent())
        record.constant = ConstantState::Dependent;
}

void Context::await_member_initializer(DataMember member)
{
    mark_member_initialized(*member.scope().owner()->as_class());
    Storage::DeclarationRecord &d = storage.declarations[member.index()];
    storage.variables[d.detail.variable_record()].instantiation =
        Instantiation::Used;
}

void Context::default_member_initializer(DataMember member,
                                         Expression initializer)
{
    Storage::DeclarationRecord &d = storage.declarations[member.index()];
    storage.variables[d.detail.variable_record()].initializer =
        initializer.index();
    storage.variables[d.detail.variable_record()].instantiation =
        Instantiation::NotBegun;
    /* [class.default.ctor]/3.3, and /3.4 of each class an anonymous union
       or struct with the member is in */
    Class enclosing = *member.scope().owner()->as_class();
    get_record(enclosing).nontrivial_default_constructor = true;
    for (auto holder = enclosing.anonymous_object();
         holder && holder->as_data_member();
         holder = enclosing.anonymous_object()) {
        enclosing = *holder->scope().owner()->as_class();
        get_record(enclosing).nontrivial_default_constructor = true;
    }
    for (PendingInvocation &pending : pending_invocations)
        if (!pending.member && !pending.argument)
            pending.member = member.index();
}

void Context::invocations_of_argument(uint32_t first, Expression value)
{
    for (uint32_t i = first; i < pending_invocations.size(); i++)
        if (!pending_invocations[i].member && !pending_invocations[i].argument)
            pending_invocations[i].argument = value.index();
}

void Context::uses_of(Expression value, uint32_t first)
{
    if (first < default_uses.size())
        uses_of_default.try_emplace(
            value.index().hashed(),
            DefaultUses{.first = first, .count = default_uses.size() - first});
}

bool Context::invocations_in_progress() const
{
    if (pending_invocations.empty())
        return false;
    const PendingInvocation &last =
        pending_invocations[pending_invocations.size() - 1];
    return !last.member && !last.argument;
}

void Context::invocation_taken(Expression name)
{
    /* (those in progress are the last ones) */
    uint32_t count = pending_invocations.size();
    uint32_t first = count;
    while (first > 0 && !pending_invocations[first - 1].member &&
           !pending_invocations[first - 1].argument)
        first--;
    uint32_t kept = first;
    for (uint32_t i = first; i < count; i++)
        if (pending_invocations[i].call != name.index())
            pending_invocations[kept++] = pending_invocations[i];
    pending_invocations.truncate(kept);
}

void Context::enter_function(Type returns, ParameterList parameters,
                             ParameterList names, Optional<Function> function)
{
    return_type = returns;
    current = Scope(storage, region(none_value, ScopeKind::FunctionParameters));
    if (function)
        storage.scopes[current.index()].function = function->index();
    /* [basic.scope.param]/1: each named parameter is a variable of the
       function parameter scope */
    auto named = names.begin();
    for (Parameter parameter : parameters) {
        Parameter name = *named;
        ++named;
        if (name.name)
            align_parameter(
                declare_variable(name.where, *name.name, parameter.type,
                                 {.duration = StorageDuration::Automatic,
                                  .constexpr_ = false,
                                  .internal = false,
                                  .defined = true}),
                parameter.type, name.alias_alignment);
    }
}

void Context::align_parameter(Variable declared, Type type, uint32_t alias)
{
    if (!alias)
        return;
    SymbolAttributes of_type;
    of_type.alias_alignment = alias;
    if (!type.as_pointer() && !type.as_reference() && !type.is_dependent())
        if (auto natural = layout(type); natural && alias > natural->alignment)
            of_type.alignment = alias;
    declared.add_symbol_attributes(*this, of_type);
}

bool Context::in_template() const
{
    if (instantiating)
        return false;
    for (Optional<Scope> s = current; s; s = s->enclosing())
        if (s->is_template_parameters())
            return true;
    return false;
}

bool Context::body_waits(Function function) const
{
    if (waiting_bodies.empty())
        return false;
    auto found = waiting_bodies.find(function.index().hashed());
    return found != waiting_bodies.end() && found->second.imported;
}

Optional<DeclarationIndex>
Context::namespace_limit(Optional<DeclarationIndex> before) const
{
    if (!before) {
        if (waiting_body)
            return waiting_body->next;
        return none_value;
    }
    if (waited_bodies.empty())
        return before;
    /* (written in a body that waited, or in a lambda's or a local class's
       function there) */
    for (Optional<Scope> region = current; region;
         region = region->enclosing()) {
        if (region->kind() != ScopeKind::FunctionParameters)
            continue;
        auto function = region->function();
        if (!function)
            continue;
        auto waited = waited_bodies.find(function->index().hashed());
        if (waited != waited_bodies.end())
            return waited->second;
    }
    return before;
}

DeclarationIndex Context::written_at(Scope scope) const
{
    if (waiting_body && scope.kind() == ScopeKind::Namespace)
        return waiting_body->next;
    return next_declaration();
}

DeclarationIndex Context::next_declaration() const
{
    return storage.declarations.next();
}

LabelIndex Context::next_label() const
{
    return storage.labels.next();
}

void Context::enter_block()
{
    current = Scope(storage, region(none_value, ScopeKind::Block));
}

/* [stmt.label]/1: a label's scope is its function, from the function's
   parameter scope inwards, unless a block declares it */
Optional<Label> Context::find_label(Name name) const
{
    for (Optional<Scope> s = current; s; s = s->enclosing()) {
        if (auto found = kept_in(storage.label_names, {s->index(), name}))
            return Label(storage, *found);
        if (s->kind() != ScopeKind::Block)
            return none_value;
    }
    return none_value;
}

Label Context::make_label(Name name, Location at, bool local)
{
    Scope region = current;
    if (!local)
        while (region.kind() == ScopeKind::Block)
            region = *region.enclosing();
    Label made(storage, storage.labels.append({.name = name,
                                               .where = at,
                                               .scope = none_value,
                                               .before = none_value}));
    storage.label_names.try_emplace({region.index(), name}, made.index());
    function_labels.append(made);
    return made;
}

void Context::place_label(Label label, Location at)
{
    Storage::LabelRecord &record = storage.labels[label.index()];
    record.where = at;
    record.scope = current.index();
    record.before = storage.declarations.next();
}

Assembly Context::make_assembly(const AssemblyForm &form,
                                const ScratchFrame<AssemblyPart> &parts)
{
    AssemblyPartIndex first = storage.assembly_parts.next();
    for (AssemblyPart part : parts) {
        Storage::AssemblyPartRecord record{.kind = part.kind,
                                           .name = part.name,
                                           .constraint = part.constraint,
                                           .operand = none_value,
                                           .label = none_value};
        if (part.operand)
            record.operand = part.operand->index();
        if (part.label)
            record.label = part.label->index();
        storage.assembly_parts.append(record);
    }
    return {storage,
            storage.assemblies.append(
                {.form = form, .first = first, .count = parts.size()})};
}

void Context::take_address(Label label)
{
    storage.labels[label.index()].address_taken = true;
}

void Context::restrict_entry(ScopeEntry entry)
{
    storage.scopes[current.index()].entry = entry;
}

Context::Context(TokenStream &tokens, DiagnosticSink &sink)
    : Diagnostics(tokens, sink),
      current(storage, region(none_value, ScopeKind::Namespace)),
      global(current)
{
    if (pointer_layout().size < sizeof(uint64_t))
        constants.narrow_addresses();
}

ScopeIndex Context::region(Optional<DeclarationIndex> owner, ScopeKind kind)
{
    /* (the first region is the global namespace's, in none) */
    Optional<ScopeIndex> enclosing;
    uint16_t levels = 0;
    if (storage.scopes.size()) {
        enclosing = current.index();
        levels = current.template_levels();
    }
    /* [basic.link]/4: "An unnamed namespace or a namespace declared
       directly or indirectly within an unnamed namespace has internal
       linkage", and so has what they contain */
    bool unnamed = enclosing && storage.scopes[*enclosing].unnamed;
    if (kind == ScopeKind::Namespace && owner)
        unnamed = unnamed || storage.declarations[*owner].name == Name(0);
    bool in_template_parameters =
        kind == ScopeKind::TemplateParameters ||
        (enclosing && storage.scopes[*enclosing].in_template_parameters);
    return storage.scopes.append(
        {.owner = owner,
         .enclosing = enclosing,
         .kind = kind,
         .unnamed = unnamed,
         .in_template_parameters = in_template_parameters,
         .template_levels = levels,
         .first = none_value,
         .last = none_value});
}

/* [module.interface]/2: "A namespace-definition is exported if" it
   "contains an export-declaration" */
void Context::export_around(Scope in)
{
    if (!exporting)
        return;
    for (Optional<Declaration> around = in.owner();
         around && around->as_namespace(); around = around->scope().owner())
        storage.declarations[around->index()].exported = true;
}

void Context::export_again(Declaration known)
{
    if (!exporting || current.kind() != ScopeKind::Namespace)
        return;
    export_around(current);
    storage.module_units.share(known.index(), storage.module_units.current(),
                               true);
}

DeclarationIndex Context::create(Name name, Location at, Declared declared,
                                 Scope in)
{
    export_around(in);
    /* [dcl.link]/5: "A C language linkage is ignored in determining the
       language linkage of the names of class members", and a local name
       has none */
    bool namespace_member = in.kind() == ScopeKind::Namespace;
    return storage.declarations.append(
        {.name = name,
         .where = at,
         .defined = declared.defined,
         .internal = declared.internal,
         .c_language = c_language && namespace_member,
         .attached = attached && namespace_member,
         .exported = exporting && namespace_member,
         .detail = declared.detail,
         .scope = in.index(),
         .next = none_value,
         .same_name = none_value});
}

void Context::publish(DeclarationIndex made)
{
    Storage::DeclarationRecord &record = storage.declarations[made];
    /* (a using-declarator of a known base introduced what it names, one of
       constructors no name) */
    bool named = record.detail.kind() != DeclarationKind::StaticAssert &&
                 record.detail.kind() != DeclarationKind::Friend;
    if (auto using_ = Declaration(storage, made).as_base_using())
        named = !using_->resolved && !using_->constructors;
    if (named)
        chain_name(record.scope, record.name, made);
    /* (a call in a type may choose another function) */
    if (storage.scopes[record.scope].kind == ScopeKind::Namespace)
        substituted_types.found_otherwise();
    Storage::ScopeRecord &here = storage.scopes[record.scope];
    if (here.last)
        storage.declarations[*here.last].next = made;
    else
        here.first = made;
    here.last = made;
}

void Context::hide(DeclarationIndex made)
{
    Storage::DeclarationRecord &record = storage.declarations[made];
    Storage::HiddenKey key = storage.hidden_key(Declaration(storage, made));
    record.hidden = true;
    record.next = storage.newest_hidden(record.scope, key);
    storage.hidden_names.insert_or_assign({record.scope, key}, made);
}

DeclarationIndex Context::declare(Name name, Location at, Declared declared)
{
    DeclarationIndex made = create(name, at, declared, current);
    publish(made);
    return made;
}

/* the entity `introduction` stands for is a class or enumeration */
bool Context::names_type(DeclarationIndex introduction) const
{
    Declaration target =
        LookupEntry(Declaration(storage, introduction)).target();
    return target.as_class() || target.as_enumeration();
}

/* ... one whose name hides a class's or enumeration's */
bool Context::hides_types(DeclarationIndex introduction) const
{
    Declaration target =
        LookupEntry(Declaration(storage, introduction)).target();
    if (auto t = target.as_template())
        return t->templated() == DeclarationKind::Function;
    return target.as_function() || target.as_variable() ||
           target.as_data_member() || target.as_enumerator();
}

void Context::record_initializer_check(Expression initializer, Expression held)
{
    check_element(initializer.stored_in(storage) && held.stored_in(storage));
    storage.initializer_checks.insert_or_assign(initializer.index(),
                                                held.index());
}

Optional<Expression> Context::initializer_check(Expression initializer) const
{
    check_element(initializer.stored_in(storage));
    if (auto held = kept_in(storage.initializer_checks, initializer.index()))
        return expression(*held);
    return none_value;
}

void Context::record_local_instance(Variable pattern, Variable instance)
{
    check_element(Declaration(pattern).stored_in(storage) &&
                  Declaration(instance).stored_in(storage));
    if (auto function = instance.scope().function())
        storage.local_instances.try_emplace(
            {Declaration(pattern).index(), Declaration(*function).index()},
            Declaration(instance).index());
    if (instance.storage_duration() != StorageDuration::Automatic)
        static_patterns.try_emplace(Declaration(instance).index(),
                                    Declaration(pattern).index());
}

void Context::record_local_instance(Function pattern, Function instance,
                                    Function body)
{
    check_element(Declaration(pattern).stored_in(storage) &&
                  Declaration(instance).stored_in(storage) &&
                  Declaration(body).stored_in(storage));
    storage.local_instances.try_emplace(
        {Declaration(pattern).index(), Declaration(body).index()},
        Declaration(instance).index());
}

Optional<Declaration> Context::local_instance(Declaration pattern,
                                              Function function) const
{
    check_element(pattern.stored_in(storage) &&
                  Declaration(function).stored_in(storage));
    if (auto found = kept_in(storage.local_instances,
                             {pattern.index(), Declaration(function).index()}))
        return Declaration(storage, *found);
    return none_value;
}

/* its name's chain in scope `in`: an overload set, or a declaration a
   later one hides */
/* prefix-fact.h: `made` is found by the name in the namespace, and
   ([namespace.def]/7) in those an inline one is of */
void Context::tell_named(Scope in, Name name, DeclarationIndex made) const
{
    if (in.kind() != ScopeKind::Namespace)
        return;
    for (;;) {
        (*storage.watch)
            .gains({.kind = PrefixSearched::Kind::Name,
                    .of = in.index().hashed(),
                    .name = name.hashed()},
                   Declaration(storage, made).watched());
        auto owner = in.owner();
        auto around = in.enclosing();
        if (!owner || !around || !owner->as_namespace() ||
            !owner->as_namespace()->is_inline())
            return;
        in = *around;
    }
}

void Context::chain_name(ScopeIndex in, Name name, DeclarationIndex made)
{
    if (storage.watch) [[unlikely]]
        tell_named(scope_at(in), name, made);
    if (auto same = storage.names_first(in, name)) {
        /* [basic.scope.hiding]/2: "A class name or enumeration name can be
           hidden by the name of a variable, data member, function, or
           enumerator declared in the same scope", in either order */
        if (!(name == Name(0)) && names_type(*same) != names_type(made)) {
            Storage::ScopeRecord &here = storage.scopes[in];
            if (names_type(made) && hides_types(*same)) {
                storage.declarations[made].same_name = here.hidden_types;
                here.hidden_types = made;
                return;
            }
            if (names_type(*same) && hides_types(made)) {
                storage.declarations[*same].same_name = here.hidden_types;
                here.hidden_types = *same;
                storage.names.insert_or_assign({in, name}, made);
                return;
            }
        }
        DeclarationIndex tail = *same;
        while (auto after = storage.declarations[tail].same_name)
            tail = *after;
        storage.declarations[tail].same_name = made;
    } else {
        storage.add_first_name(in, name, made);
    }
}

Declaration Context::declare_using(Location at, Declaration target)
{
    return declare_using(at, target, target.name());
}

Declaration Context::declare_in_block(Location at, Declaration target)
{
    Declaration made = declare_using(at, target);
    storage.declarations[made.index()].block_declaration = true;
    return made;
}

bool Context::declared_unbounded(Variable variable) const
{
    if (block_arrays.empty())
        return false;
    for (Optional<Scope> in = scope(); in && in->kind() != ScopeKind::Namespace;
         in = in->enclosing()) {
        bool declared = false;
        bool bounded = false;
        for (const BlockArray &array : block_arrays)
            if (array.variable == variable && array.scope == *in) {
                declared = true;
                bounded = bounded || array.bounded;
            }
        if (declared)
            return !bounded;
    }
    return false;
}

void Context::nominate(Namespace nominated, Location at)
{
    /* (an unnamed namespace's is written nowhere: it comes with whichever
       definition of the namespace is first) */
    uint32_t token = UINT32_MAX;
    if (!nominated.is_unnamed())
        token = at.token_number();
    Storage::ScopeRecord &here = storage.scopes[current.index()];
    here.directives = storage.using_directives.append(
        {.nominated = nominated.index(),
         .before = next_declaration(),
         .next = here.directives,
         .token = token,
         .unit = storage.module_units.current()});
    if (current.kind() != ScopeKind::Namespace)
        return;
    substituted_types.found_otherwise();
    gains(PrefixSearched::Kind::Directives, current.index().hashed(),
          {.number = UINT64_MAX, .token = token});
}

/* [basic.scope.namespace]/2: a using-directive is seen by the units of its
   module alone */
bool Context::sees_directive(UsingDirectiveIndex directive) const
{
    const ModuleUnits &units = storage.module_units;
    ModuleUnitNumber unit = storage.using_directives[directive].unit;
    return !units.filters || unit == units.current() ||
           units.sight(units.current(), unit) == ModuleUnits::Sight::SameModule;
}

void Context::follow_module_units()
{
    storage.module_units.several = true;
    storage.module_units.filters = true;
    units = storage.module_units;
}

void Context::enter_module(ModuleUnitPart part, Name module)
{
    /* (a private fragment is its interface unit's) */
    module_initializer = part != ModuleUnitPart::Implementation;
    unit_part = part;
    named_module = module;
    attached = true;
    /* the module's name, without the partition's */
    size_t length = 0;
    const char *spelled = spelling(module, &length);
    OwnedBuffer primary;
    for (size_t i = 0; i < length && spelled[i] != ':'; i++)
        common::buffer_append(primary.get(), spelled + i, 1);
    common::buffer_append(primary.get(), "", 1);
    storage.module_units.name(storage.module_units.current(),
                              name_of(primary.data()), next_declaration());
}

ImportedUnit::ImportedUnit(Context &context, ModuleUnitNumber unit,
                           TokenIndex first, TokenIndex end)
    : context(context), importer(context.storage.module_units.current()),
      end(end), importer_attaches(context.attached),
      c_language(context.c_language, false),
      cxx_language(context.cxx_language, false),
      linkage_direct(context.linkage_direct, false),
      module_initializer(context.module_initializer, false),
      attached(context.attached, false), exporting(context.exporting, false),
      unit_part(context.unit_part, ModuleUnitPart::Global),
      named_module(context.named_module, none_value),
      current(context.current, context.global),
      analysed(context.analysed_declaration)
{
    context.enter_module_unit(unit);
    context.enter_module_text(first);
}

ImportedUnit::~ImportedUnit()
{
    context.enter_module_unit(importer);
    context.storage.module_units.enter_text(end.index(), importer,
                                            importer_attaches);
}

InstantiationUnit::InstantiationUnit(Context &context, Location pattern)
    : context(context), from(context.storage.module_units.current()),
      attached(context.attached), exporting(context.exporting, false),
      filters(context.storage.module_units.filters,
              context.storage.module_units.several)
{
    if (!context.several_module_units())
        return;
    context.instantiation_units.append(from);
    ModuleUnits::Text written =
        context.module_units().text_at(Context::number(pattern));
    context.enter_module_unit(written.unit);
    context.attached = written.attached;
}

InstantiationUnit::~InstantiationUnit()
{
    if (!context.several_module_units())
        return;
    context.instantiation_units.resize(context.instantiation_units.size() - 1);
    context.enter_module_unit(from);
}

bool Context::sees_from_context(Declaration declared) const
{
    const ModuleUnits &units = storage.module_units;
    if (!units.filters || storage.seen_from(units.current(), declared.index()))
        return true;
    for (ModuleUnitNumber unit : instantiation_units)
        if (storage.seen_from(unit, declared.index()))
            return true;
    return false;
}

void Context::enter_module_unit(ModuleUnitNumber unit)
{
    storage.module_units.enter(unit, next_declaration());
}

void Context::share_with_unit(DeclarationIndex from, DeclarationIndex to)
{
    ModuleUnits &units = storage.module_units;
    for (DeclarationIndex d = from; d.precedes(to);
         d = storage.declarations.following(d))
        if (Declaration(storage, d).scope().kind() == ScopeKind::Namespace &&
            !storage.declarations[d].attached)
            units.share(d, units.current(), exporting);
}

void Context::share_global(DeclarationIndex declared)
{
    const Storage::DeclarationRecord &known = storage.declarations[declared];
    if (!known.attached && !known.internal)
        storage.module_units.share(declared, storage.module_units.current(),
                                   exporting);
}

/* [basic.link]/8: what the global module's declarations of a name in the
   current scope declare, in whichever units, is what a new one there may
   declare again */
void Context::share_name(Name name)
{
    for (auto d = storage.names_first(current.index(), name); d;
         d = storage.declarations[*d].same_name)
        share_global(*d);
    for (auto d = storage.scopes[current.index()].hidden_types; d;
         d = storage.declarations[*d].same_name)
        if (storage.declarations[*d].name == name)
            share_global(*d);
}

void Context::share_with_friend(Scope region, Name name)
{
    ModuleUnits &units = storage.module_units;
    if (!units.several || region.kind() != ScopeKind::Namespace)
        return;
    Restore<Scope> in(current, region);
    share_name(name);
    if (!attached)
        return;
    auto module = units.module_of(units.current());
    for (auto d = storage.names_first(region.index(), name); d;
         d = storage.declarations[*d].same_name) {
        const Storage::DeclarationRecord &known = storage.declarations[*d];
        if (known.attached && !known.internal && module &&
            units.module_of(units.unit_of(*d)) == module)
            units.share(*d, units.current(), false);
    }
}

bool Context::is_other_units(Declaration entity) const
{
    const ModuleUnits &units = storage.module_units;
    if (!units.several)
        return false;
    /* (a definition apart from the first declaration may be another unit's) */
    Optional<Location> defined;
    if (auto f = entity.as_function(); f && f->body())
        defined = f->body()->where();
    else if (auto v = entity.as_variable(); v && v->is_defined())
        defined = v->definition_where();
    Declaration named = entity;
    for (;;) {
        Explicitly how = Explicitly::No;
        if (auto f = named.as_function())
            how = f->explicitly();
        else if (auto v = named.as_variable())
            how = v->explicitly();
        else if (auto c = named.as_class())
            how = c->explicitly();
        if (how == Explicitly::Instantiated || how == Explicitly::Specialized)
            return !units.is_shared(named.index(), own_module_unit);
        Optional<Scope> around = named.scope();
        while (around && around->kind() != ScopeKind::Namespace &&
               !around->owner())
            around = around->enclosing();
        if (!around || around->kind() == ScopeKind::Namespace)
            break;
        named = *around->owner();
    }
    if (defined && units.text_at(number(*defined)).unit == own_module_unit)
        return false;
    return units.unit_of(named.index()) != own_module_unit &&
           !units.is_shared(named.index(), own_module_unit);
}

DeclarationIndex Context::declared_after(UsingDirectiveIndex directive) const
{
    return storage.using_directives[directive].before;
}

Namespace Context::next_directive(Optional<UsingDirectiveIndex> &cursor) const
{
    const UsingDirectiveRecord &d = storage.using_directives[*cursor];
    cursor = d.next;
    return {storage, d.nominated};
}

LookupResult Context::found_together(CheckedSpan<const Declaration> found)
{
    Run<DeclarationIndex> others{.first = storage.found_together.next()};
    for (Declaration d : found)
        if (!(d == found[0])) {
            storage.found_together.append(d.index());
            others.count++;
        }
    return {found[0], others};
}

Declaration Context::declare_using(Location at, Declaration target, Name name)
{
    export_around(current);
    bool namespace_member = current.kind() == ScopeKind::Namespace;
    DeclarationIndex made = storage.declarations.append(
        {.name = name,
         .where = at,
         .defined = true,
         .internal = false,
         .c_language = false,
         .attached = attached && namespace_member,
         .exported = exporting && namespace_member,
         .detail = DeclarationDetail::using_target(target.index()),
         .scope = current.index(),
         .next = none_value,
         .same_name = none_value});
    chain_name(current.index(), name, made);
    if (namespace_member)
        substituted_types.found_otherwise();
    return {storage, made};
}

FunctionParameters Context::parameters_start() const
{
    return {.first = storage.parameters.next(), .count = 0, .variadic = false};
}

Type Context::written_parameter(Location where)
{
    for (const WrittenParameter &written : written_parameters)
        if (written.where == where)
            return bound_type(written.type);
    VBUG("a parameter written by an alias template that was not kept");
}

Optional<Context::WrittenByAlias> Context::written_by_alias(Type type) const
{
    if (!type.is_dependent())
        return none_value;
    if (!type.as_array())
        type = type.unqualified();
    for (const WrittenByAlias &kept : types_by_alias)
        if (kept.written == type.stored())
            return kept;
    return none_value;
}

void Context::add_parameter(FunctionParameters &list, Parameter parameter)
{
    /* (a list is one run: when another was made after its last parameter,
       an instantiation's while this one's declarator is read, its
       parameters so far are moved to the end) */
    if (!(list.first.after(list.count) == storage.parameters.next())) {
        ParameterIndex moved = storage.parameters.next();
        for (uint32_t i = 0; i < list.count; i++) {
            ParameterRecord copy = storage.parameters[list.first.after(i)];
            storage.parameters.append(copy);
        }
        list.first = moved;
    }
    ParameterRecord record{.type = parameter.type.stored(),
                           .where = parameter.where,
                           .name = parameter.name,
                           .has_default = parameter.has_default,
                           .default_refused = parameter.default_refused,
                           .object_size = parameter.object_size,
                           .alias_alignment = parameter.alias_alignment,
                           .written_by_alias = parameter.written_by_alias,
                           .adjustment = parameter.adjustment,
                           .explicit_object = parameter.explicit_object,
                           .lifetimebound = parameter.lifetimebound,
                           .alignment = parameter.alignment,
                           .null_argument = parameter.null_argument};
    list.lifetimebound = list.lifetimebound || record.lifetimebound;
    list.null_arguments = list.null_arguments || record.alignment ||
                          record.null_argument != NullArgument::Unsaid;
    if (parameter.default_argument)
        record.default_argument = parameter.default_argument->index();
    storage.parameters.append(record);
    list.count++;
}

void Context::hide_default_arguments(Function function, bool all)
{
    FunctionParameters list = get_record(function).parameters;
    for (uint32_t i = 0; i < list.count; i++) {
        ParameterRecord &record = storage.parameters[list.first.after(i)];
        HiddenDefault hidden{.function = function,
                             .parameter = i,
                             .has_default = false,
                             .value = none_value};
        if (all) {
            hidden.has_default = record.has_default;
            hidden.value = record.default_argument;
            record.has_default = false;
            record.default_argument = none_value;
        }
        hidden_defaults.append(hidden);
    }
}

void Context::restore_default_arguments(uint32_t from)
{
    while (hidden_defaults.size() > from) {
        HiddenDefault hidden = hidden_defaults[hidden_defaults.size() - 1];
        hidden_defaults.resize(hidden_defaults.size() - 1);
        FunctionParameters list = get_record(hidden.function).parameters;
        ParameterRecord &record =
            storage.parameters[list.first.after(hidden.parameter)];
        record.has_default = hidden.has_default;
        record.default_argument = hidden.value;
    }
}

void Context::set_declarator_scope(Function function, Scope region)
{
    get_record(function).parameters.scope = region.index();
}

void Context::set_default_argument(Function function, uint32_t i,
                                   Optional<Expression> value)
{
    check_element(i < function.parameters().size());
    const Storage::DeclarationRecord &d =
        storage.declarations[function.index()];
    ParameterRecord &record =
        storage.parameters[storage.functions[d.detail.function_record()]
                               .parameters.first.after(i)];
    if (!record.has_default)
        altered(function);
    if (!record.has_default && !Declaration(function).instantiated_from())
        substituted_types.found_otherwise();
    record.has_default = true;
    if (value)
        record.default_argument = value->index();
}

void Context::set_default_argument(FunctionParameters list, uint32_t i,
                                   Expression value)
{
    check_element(i < list.count);
    storage.parameters[list.first.after(i)].default_argument = value.index();
}

void Context::set_parameter_type(FunctionParameters list, uint32_t i, Type type)
{
    check_element(i < list.count);
    storage.parameters[list.first.after(i)].type = type.stored();
}

void Context::refuse_null_argument(FunctionParameters list, uint32_t i,
                                   NullArgument how)
{
    check_element(i < list.count);
    storage.parameters[list.first.after(i)].null_argument = how;
}

void Context::name_object_parameter(FunctionParameters list)
{
    check_element(list.count > 0);
    storage.parameters[list.first].name = name_of("this");
}

void Context::mark_alignment_parameter(FunctionParameters list, uint32_t i)
{
    check_element(i < list.count);
    storage.parameters[list.first.after(i)].alignment = true;
}

void Context::drop_parameters(FunctionParameters list)
{
    /* (an empty list may have no first record) */
    if (list.count && list.first.after(list.count) == storage.parameters.next())
        storage.parameters.truncate(list.first);
}

FunctionRecordIndex Context::function_record(Type returns,
                                             FunctionParameters parameters,
                                             bool main,
                                             ConstexprKind constexpr_kind)
{
    return storage.functions.append({.return_type = returns.stored(),
                                     .parameters = parameters,
                                     .definition_parameters = parameters,
                                     .parameter_scope = none_value,
                                     .body = none_value,
                                     .main = main,
                                     .constexpr_kind = constexpr_kind});
}

Function Context::declare_function(Location at, Name name, Type returns,
                                   FunctionParameters parameters, bool main,
                                   ConstexprKind constexpr_kind, bool internal)
{
    FunctionRecordIndex record =
        function_record(returns, parameters, main, constexpr_kind);
    /* [namespace.udecl]/14: "When a using-declarator brings declarations
       from a base class into a derived class, member functions and member
       function templates in the derived class override and/or hide member
       functions and member function templates with the same name,
       parameter-type-list, trailing requires-clause (if any),
       cv-qualification, and ref-qualifier (if any), in a base class (rather
       than conflicting)." */
    if (current.kind() == ScopeKind::Class) {
        LookupResult earlier = declarations_here(name);
        for (auto it = earlier.begin(); it != earlier.end(); ++it)
            if (auto f = (*it).as_function();
                f && it.entry().is_using() &&
                f->parameters() == parameter_list(parameters) &&
                /* ([class.conv.fct]/1: conversion functions of other types
                   have other names) */
                (!name.is_conversion() || f->declared_return_type() == returns))
                hide_using(it.entry().introduction());
    }
    return Function(storage,
                    declare(name, at,
                            {.detail = DeclarationDetail::function(record),
                             .defined = false,
                             .internal = internal}));
}

Function Context::declare_hidden_function(Scope target, Location at, Name name,
                                          Type returns,
                                          FunctionParameters parameters,
                                          ConstexprKind constexpr_kind)
{
    /* [basic.start.main]/1: "a global function called main", befriended
       before its definition */
    size_t length = 0;
    const char *spelled = spelling(name, &length);
    bool main =
        target.is_global() && length == 4 && !memcmp(spelled, "main", 4);
    FunctionRecordIndex record =
        function_record(returns, parameters, main, constexpr_kind);
    DeclarationIndex made = create(
        name, at, {.detail = DeclarationDetail::function(record)}, target);
    hide(made);
    return {storage, made};
}

Optional<Template> Context::builtin_template(Name name, Location at)
{
    static constexpr std::array<std::string_view, builtin_template_count>
        spelled{"__make_integer_seq", "__type_pack_element",
                "__builtin_common_type", "__builtin_dedup_pack"};
    size_t length = 0;
    const char *written = spelling(name, &length);
    for (size_t i = 0; i < spelled.size(); i++) {
        if (std::string_view(written, length) != spelled[i])
            continue;
        if (!builtin_templates[i]) {
            ScratchFrame<TemplateParameter> none(scratch);
            builtin_templates[i] = declare_hidden_template(
                global, at, name, DeclarationKind::TypeAlias, none);
        }
        return builtin_templates[i];
    }
    return none_value;
}

Optional<BuiltinTemplate> Context::builtin_template_of(Template of) const
{
    for (size_t i = 0; i < builtin_templates.size(); i++)
        if (builtin_templates[i] && *builtin_templates[i] == of)
            return static_cast<BuiltinTemplate>(i);
    return none_value;
}

Optional<SpecializationIndex> Context::dedup_pack_of(Type type) const
{
    auto written = type.as_dependent_specialization();
    if (!written)
        return none_value;
    if (builtin_template_of(specialization(*written).of()) !=
        BuiltinTemplate::DedupPack)
        return none_value;
    return written;
}

Function Context::builtin_function(const BuiltinDescriptor &builtin,
                                   Location at, Name name, Type returns,
                                   CheckedSpan<const Type> parameters)
{
    /* (a custom-checked builtin is declared once for each signature) */
    auto declared_as = [&](Function f) {
        if (f.name() != name || f.return_type() != returns ||
            f.parameters().size() != parameters.size())
            return false;
        uint32_t i = 0;
        uint32_t different = 0;
        for (Parameter parameter : f.parameters())
            different +=
                static_cast<uint32_t>(parameter.type != parameters[i++]);
        return different == 0;
    };
    /* (x86-64's rows follow the others', and WebAssembly's follow those) */
    auto row = static_cast<uint32_t>(&builtin - builtin_table.data());
    if (*builtin.signature && is_wasm())
        row = static_cast<uint32_t>(&builtin - wasm_builtin_table.data()) +
              static_cast<uint32_t>(builtin_table.size() +
                                    x86_builtin_table.size());
    else if (*builtin.signature)
        row = static_cast<uint32_t>(&builtin - x86_builtin_table.data()) +
              static_cast<uint32_t>(builtin_table.size());
    Optional<Function> &first = builtin_functions[row];
    if (first && declared_as(*first))
        return *first;
    for (Function other : builtin_overloads)
        if (declared_as(other))
            return other;
    FunctionParameters list = parameters_start();
    list.non_throwing = builtin.nothrow;
    list.variadic = builtin.most > parameters.size() && !builtin.custom_checked;
    for (Type parameter : parameters)
        add_parameter(list,
                      {.type = parameter, .where = at, .name = none_value});
    ConstexprKind constexpr_kind = ConstexprKind::None;
    if (builtin.constexpr_)
        constexpr_kind = ConstexprKind::Constexpr;
    if (builtin.id == BuiltinId::IsWithinLifetime)
        constexpr_kind = ConstexprKind::Consteval;
    Function made = declare_hidden_function(global, at, name, returns, list,
                                            constexpr_kind);
    rare_record(made).builtin = static_cast<uint16_t>(row + 1);
    if (builtin.noreturn_)
        made.mark_noreturn(*this);
    if (!first)
        first = made;
    else
        builtin_overloads.append(made);
    return made;
}

void Context::befriend(Class of, Declaration friend_)
{
    if (of.is_friend(friend_))
        return;
    Storage::ClassRecord &c =
        storage.classes[storage.declarations[of.index()].detail.class_record()];
    c.friends = storage.friends.append(
        {.of = of.index(), .friend_ = friend_.index(), .next = c.friends});
    substituted_types.found_otherwise();
}

Declaration Context::next_friend(Optional<FriendIndex> &cursor) const
{
    const FriendRecord &f = storage.friends[*cursor];
    cursor = f.next;
    return {storage, f.friend_};
}

Optional<Function> Context::hidden_friend(Scope target, Name name,
                                          ParameterList parameters) const
{
    for (Optional<DeclarationIndex> d = storage.newest_hidden(
             target.index(), storage.hidden_key(name, parameters));
         d; d = storage.declarations[*d].next) {
        if (storage.declarations[*d].name != name)
            continue;
        auto function = Declaration(storage, *d).as_function();
        /* ([temp.friend]/9: a constrained one is its class's alone, and a
           class template's definition declares nothing before a
           specialization of it; nor is a function template's explicit
           specialization declared before) */
        if (function && function->parameters() == parameters &&
            !function->specialization() &&
            !function->trailing_requires_clause() &&
            !function->is_befriended_pattern())
            return function;
    }
    return none_value;
}

Optional<Template> Context::hidden_template(Scope target, Name name) const
{
    for (Optional<DeclarationIndex> d =
             storage.newest_hidden(target.index(), storage.hidden_key(name));
         d; d = storage.declarations[*d].next) {
        if (storage.declarations[*d].name != name)
            continue;
        auto t = Declaration(storage, *d).as_template();
        if (t && t->templated() == DeclarationKind::Function && t->pattern())
            return t;
    }
    return none_value;
}

Optional<Variable> Context::hidden_variable(Scope target, Name name) const
{
    for (Optional<DeclarationIndex> d =
             storage.newest_hidden(target.index(), storage.hidden_key(name));
         d; d = storage.declarations[*d].next) {
        if (storage.declarations[*d].name != name)
            continue;
        auto variable = Declaration(storage, *d).as_variable();
        if (variable && !variable->specialization())
            return variable;
    }
    return none_value;
}

Class Context::declare_hidden_class(Scope target, Location at, Name name,
                                    ClassKey key)
{
    DeclarationIndex declared = create(
        name, at,
        {.detail = DeclarationDetail::class_type(storage.classes.next())},
        target);
    if (target.is_block())
        local_types.append(target.function(),
                           {.type = declared, .block = blocks.current});
    /* (its region is enclosed by the namespace's) */
    Scope outer = current;
    current = target;
    storage.classes.append(
        Storage::ClassRecord{.members = region(declared, ScopeKind::Class),
                             .key = key,
                             .first_base = storage.bases.next(),
                             .first_virtual_base = storage.bases.next()});
    current = outer;
    hide(declared);
    return {storage, declared};
}

void Context::reveal(Declaration hidden)
{
    DeclarationIndex made = hidden.index();
    /* (befriended in one unit, declared in another: it is that one's too) */
    if (storage.module_units.several)
        share_global(made);
    if (storage.watch)
        (*storage.watch).revealed(made.hashed());
    Storage::DeclarationRecord &record = storage.declarations[made];
    /* off its key's chain */
    Storage::HiddenKey key = storage.hidden_key(hidden);
    DeclarationIndex before = *storage.newest_hidden(record.scope, key);
    if (before == made) {
        if (record.next)
            storage.hidden_names.insert_or_assign({record.scope, key},
                                                  *record.next);
        else
            storage.hidden_names.erase({record.scope, key});
    } else {
        while (storage.declarations[before].next != made)
            before = *storage.declarations[before].next;
        storage.declarations[before].next = record.next;
    }
    record.hidden = false;
    record.next = none_value;
    publish(made);
}

Optional<Declaration>
Context::next_hidden_friend(Name name, Optional<FriendIndex> &cursor) const
{
    while (cursor) {
        const FriendRecord &f = storage.friends[*cursor];
        cursor = f.next;
        const Storage::DeclarationRecord &d = storage.declarations[f.friend_];
        Declaration friend_(storage, f.friend_);
        /* (a template with no pattern only records a friendship, and a
           friend specialization is its template's to find) */
        auto t = friend_.as_template();
        auto function = friend_.as_function();
        if (d.hidden && d.name == name &&
            ((function && !function->specialization()) || (t && t->pattern())))
            return friend_;
    }
    return none_value;
}

void Context::make_final(Class c)
{
    storage.classes[storage.declarations[c.index()].detail.class_record()]
        .final_ = true;
}

VariableRecordIndex Context::variable_record(Type type,
                                             VariableSpecifics specifics)
{
    return storage.variables.append({.type = type.stored(),
                                     .initializer = none_value,
                                     .constexpr_ = specifics.constexpr_,
                                     .inline_ = specifics.inline_,
                                     .constinit_ = specifics.constinit_,
                                     .copied_array = specifics.copied_array,
                                     .thread_ = specifics.thread_,
                                     .duration = specifics.duration});
}

Optional<Expression> Context::sequenced(Optional<Expression> first,
                                        Optional<Expression> later)
{
    if (!first)
        return later;
    if (!later)
        return first;
    return Expression(new (*this) CommaResult(later->where(), *first, *later));
}

Expression Context::after_bounds(Optional<Expression> bounds, Expression value)
{
    return *sequenced(bounds, value);
}

Expression Context::size_after_bounds(Optional<Expression> bounds,
                                      Expression size)
{
    if (!bounds)
        return size;
    return {new (*this) CommaResult(size.where(), *bounds, size, true)};
}

Optional<Expression> BoundsCollector::take(Location at)
{
    Optional<Expression> result;
    auto &written = context.vla.written;
    /* (a declarator makes its innermost array first) */
    for (uint32_t i = written.size(); i-- > mark;) {
        ArrayType array = *written[i].as_array();
        ExpressionIndex index{};
        if (array.is_variable()) {
            index = array.variable_bound();
        } else {
            index = array.dependent_bound();
            context.vla.dependent.append(index);
        }
        Expression bound = context.expression(index);
        result = context.sequenced(
            result, Expression(new (context) VariableBoundNode(at, bound)));
    }
    written.resize(mark);
    return result;
}

bool Context::WrittenBounds::is_dependent_bound(ExpressionIndex bound) const
{
    return std::find(dependent.begin(), dependent.end(), bound) !=
           dependent.end();
}

bool Context::WrittenBounds::is_refused_bound(ExpressionIndex bound) const
{
    return std::find(refused.begin(), refused.end(), bound) != refused.end();
}

bool BoundsCollector::any_variable() const
{
    const auto &written = context.vla.written;
    for (uint32_t i = mark; i < written.size(); i++)
        if (written[i].as_array()->is_variable())
            return true;
    return false;
}

void BoundsCollector::refuse_dependent()
{
    auto &written = context.vla.written;
    for (uint32_t i = mark; i < written.size(); i++)
        context.vla.refused.append(written[i].as_array()->dependent_bound());
    written.resize(mark);
}

const Context::CoroutineParts &Context::coroutine_parts(Function of) const
{
    for (uint32_t i = coroutines.size(); i-- > 0;)
        if (coroutines[i].of == of)
            return coroutines[i];
    VBUG("a coroutine without its parts");
}

void Context::set_written_bounds(Variable variable, Expression bounds)
{
    storage.variable_bounds.append(
        {.of = variable.index(), .bounds = bounds.index()});
}

void Context::add_parameter_bounds(Scope parameters, Expression bounds)
{
    for (auto &held : storage.parameter_bounds)
        if (held.of == parameters.index()) {
            Expression both = after_bounds(expression(held.bounds), bounds);
            held.bounds = both.index();
            return;
        }
    storage.parameter_bounds.append(
        {.of = parameters.index(), .bounds = bounds.index()});
}

Optional<Expression> Context::written_bounds(Variable variable) const
{
    for (uint32_t i = storage.variable_bounds.size(); i-- > 0;)
        if (storage.variable_bounds[i].of == variable.index())
            return Expression(storage, storage.variable_bounds[i].bounds);
    return none_value;
}

Optional<Expression> Context::parameter_bounds(Scope parameters) const
{
    for (const auto &held : storage.parameter_bounds)
        if (held.of == parameters.index())
            return Expression(storage, held.bounds);
    return none_value;
}

void Context::declared_constinit(Variable variable)
{
    Storage::DeclarationRecord &d = storage.declarations[variable.index()];
    storage.variables[d.detail.variable_record()].constinit_ = true;
}

Variable Context::declare_variable(Location at, Name name, Type type,
                                   VariableSpecifics specifics)
{
    Variable made(storage, declare(name, at,
                                   {.detail = DeclarationDetail::variable(
                                        variable_record(type, specifics)),
                                    .defined = specifics.defined,
                                    .internal = specifics.internal}));
    if (specifics.defined && specifics.duration != StorageDuration::Automatic &&
        made.scope().is_block())
        local_statics.append(
            made.scope().function(),
            {.variable = made.index(), .block = blocks.current});
    return made;
}

uint32_t Context::local_static_number(Variable local) const
{
    uint32_t number = 0;
    for (LocalStatic at : local_statics.of(local.scope().function())) {
        if (at.variable == local.index())
            break;
        if (same_symbol_name(Declaration(storage, at.variable), local))
            number++;
    }
    return number;
}

uint32_t Context::static_guard_number(Variable local) const
{
    if (auto from = static_patterns.find(Declaration(local).index());
        from != static_patterns.end())
        return static_guard_number(
            *Declaration(storage, from->second).as_variable());
    uint32_t number = 0;
    for (LocalStatic at : local_statics.of(local.scope().function())) {
        if (at.variable == Declaration(local).index())
            break;
        Variable other = *Declaration(storage, at.variable).as_variable();
        if (!other.is_thread_local())
            number++;
    }
    return number;
}

OwnedArray<Variable> Context::block_statics(Variable local) const
{
    OwnedArray<Variable> found;
    for (LocalStatic at : local_statics.of(local.scope().function()))
        found.append(*Declaration(storage, at.variable).as_variable());
    return found;
}

uint32_t Context::block_number(Declaration local) const
{
    if (auto from = local.instantiated_from())
        return block_number(*from);
    auto function = local.scope().function();
    if (local.as_variable()) {
        if (auto from = static_patterns.find(local.index());
            from != static_patterns.end())
            return block_number(Declaration(storage, from->second));
        for (LocalStatic at : local_statics.of(function))
            if (at.variable == local.index())
                return at.block;
        return 0;
    }
    for (BlockType at : local_types.of(function))
        if (at.type == local.index())
            return at.block;
    return 0;
}

Variable Context::declare_hidden_variable(Scope target, Location at, Name name,
                                          Type type,
                                          VariableSpecifics specifics)
{
    DeclarationIndex made = create(name, at,
                                   {.detail = DeclarationDetail::variable(
                                        variable_record(type, specifics)),
                                    .defined = specifics.defined,
                                    .internal = specifics.internal},
                                   target);
    hide(made);
    return {storage, made};
}

Type Context::function_type(Type returns, FunctionParameters list)
{
    ScratchFrame<Type> types(scratch);
    for (Parameter parameter : parameter_list(list))
        types.append(parameter.type.unqualified());
    Optional<ExpressionIndex> condition;
    if (has(LanguageFeature::ExceptionSpecificationInType) &&
        parameter_list(list).exception_state() == ExceptionState::Dependent)
        condition = parameter_list(list).dependent_exception().index();
    Type made =
        Type::function_of(storage, returns, types.span(),
                          type_qualifiers(parameter_list(list)), condition);
    parameters_written(parameter_list(list), made, WrittenApart::Type);
    return made;
}

Optional<Type> Context::with_convention(Type type, CallingConvention convention)
{
    if (auto function = type.as_function_type()) {
        FunctionQualifiers given = function->qualifiers();
        given.convention = convention;
        Type made = function->with_qualifiers(storage, given);
        written_as(*function, *made.as_function_type());
        return made;
    }
    CvQualifiers cv = type.qualifiers();
    if (auto pointer = type.as_pointer()) {
        auto made = with_convention(pointer->pointee(), convention);
        if (!made)
            return none_value;
        return qualified(pointer_to(*made), cv);
    }
    if (auto reference = type.as_reference()) {
        auto made = with_convention(reference->referred(), convention);
        if (!made)
            return none_value;
        return Type::reference_to(storage, *made, reference->is_lvalue());
    }
    if (auto member = type.as_member_pointer()) {
        auto made = with_convention(member->member_type(), convention);
        if (!made)
            return none_value;
        return qualified(
            Type::member_pointer_to(storage, member->class_type(), *made), cv);
    }
    return none_value;
}

Type Context::pointer_to_throwing(FunctionType function)
{
    Type made = function.without_noexcept(storage);
    written_as(function, *made.as_function_type());
    return pointer_to(made);
}

FunctionParameters Context::parameters_of(FunctionType type, Location at)
{
    FunctionParameters list = parameters_start();
    list.set_qualifiers(type.qualifiers());
    for (Type parameter : type.parameter_types())
        add_parameter(list,
                      {.type = parameter, .where = at, .name = none_value});
    return list;
}

void Context::remember_constant(Variable variable, Optional<uint64_t> value)
{
    Storage::VariableRecord &record =
        storage.variables[storage.declarations[variable.index()]
                              .detail.variable_record()];
    record.constant = ConstantState::NotConstant;
    if (value) {
        record.constant = ConstantState::Constant;
        record.value = *value;
    }
}

/* what a pointer to `member` as a member of its type's class adds to an
   offset in the class that declares it: [conv.mem]/2 a base's offset in a
   derived class, [expr.static.cast]/12 the reverse */
int64_t Context::member_adjustment(Type pointer, uint64_t value,
                                   Class owner) const
{
    if (auto offset = member_offset_of_value(value))
        return *offset;
    Class c = *pointer.as_member_pointer()->class_type().as_class();
    if (Declaration(c) == Declaration(owner))
        return 0;
    if (auto up = c.find_base(owner); up.count)
        return static_cast<int64_t>(up.first_offset);
    return -static_cast<int64_t>(owner.find_base(c).first_offset);
}

void Context::refuse_constant(Variable variable)
{
    storage
        .variables[storage.declarations[variable.index()]
                       .detail.variable_record()]
        .constant = ConstantState::Refused;
}

void Context::initialize_directly(Variable variable)
{
    storage
        .variables[storage.declarations[variable.index()]
                       .detail.variable_record()]
        .directly_initialized = true;
}

void Context::refuse_initializer(Variable variable)
{
    storage
        .variables[storage.declarations[variable.index()]
                       .detail.variable_record()]
        .initializer_refused = true;
}

void Context::reference(Variable variable)
{
    storage
        .variables[storage.declarations[variable.index()]
                       .detail.variable_record()]
        .referenced = true;
}

void Context::followed_name(Variable variable, Location at)
{
    auto &record = storage.variables[storage.declarations[variable.index()]
                                         .detail.variable_record()];
    if (!record.referenced) {
        if (!assigned_by_statement(at) || !(variable.scope() == scope()))
            return;
        record.assigned_first = true;
        last_assigned = variable;
        last_assigned_at = at;
    } else if (last_assigned && *last_assigned == variable) {
        if (!ends_statement(*last_assigned_at, at))
            record.assigned_first = false;
        last_assigned = none_value;
    }
}

void Context::local_declared(Variable variable)
{
    if (Declaration(variable).scope().is_block() && enables("unused-variable"))
        local_variables.append(variable.index());
}

Variable Context::local_variable(uint32_t i) const
{
    return *Declaration(storage, local_variables[i]).as_variable();
}

void Context::keep_temporaries(Variable variable)
{
    storage
        .variables[storage.declarations[variable.index()]
                       .detail.variable_record()]
        .keeps_temporaries = true;
}

bool Context::begin_constant(Variable variable)
{
    Storage::VariableRecord &record =
        storage.variables[storage.declarations[variable.index()]
                              .detail.variable_record()];
    if (record.constant == ConstantState::Evaluating)
        return false;
    record.constant = ConstantState::Evaluating;
    return true;
}

void Context::end_constant(Variable variable,
                           Optional<Optional<uint64_t>> found)
{
    if (found) {
        remember_constant(variable, *found);
        return;
    }
    storage
        .variables[storage.declarations[variable.index()]
                       .detail.variable_record()]
        .constant = ConstantState::Unknown;
}

/* (one that is instantiated is defined where it is needed, by whoever needs
   it) */
void Context::gains_definition(Declaration defined, Location at) const
{
    if (storage.watch && !defined.instantiated_from())
        gains(PrefixSearched::Kind::Definition, defined.index().hashed(),
              {.number = UINT64_MAX, .token = at.token_number()});
}

void Context::define_variable(Variable variable, Location at, bool inline_)
{
    auto &record = storage.variables[storage.declarations[variable.index()]
                                         .detail.variable_record()];
    record.defined_at = at;
    record.inline_ = record.inline_ || inline_;
    storage.declarations[variable.index()].defined = true;
    gains_definition(variable, at);
    /* (its value, or its type's bound, may be known now) */
    if (!Declaration(variable).instantiated_from())
        substituted_types.found_otherwise();
}

void Context::forget_definition(Variable variable)
{
    Storage::DeclarationRecord &d = storage.declarations[variable.index()];
    d.defined = false;
    storage.variables[d.detail.variable_record()].initializer = none_value;
}

void Context::define_outside(Variable variable, bool has_initializer)
{
    auto &record = storage.variables[storage.declarations[variable.index()]
                                         .detail.variable_record()];
    record.defined_outside = true;
    record.initialized_outside = has_initializer;
}

void Context::declare_inline(Variable variable, bool inline_)
{
    altered(variable);
    storage
        .variables[storage.declarations[variable.index()]
                       .detail.variable_record()]
        .inline_ = inline_;
}

void Context::declare_constexpr(Variable variable)
{
    altered(variable);
    storage
        .variables[storage.declarations[variable.index()]
                       .detail.variable_record()]
        .constexpr_ = true;
}

void Context::bind_variable(Variable variable, Expression lvalue)
{
    storage
        .variables[storage.declarations[variable.index()]
                       .detail.variable_record()]
        .binding = lvalue.index();
}

void Context::deduced_when_instantiated(Variable variable, Type declared)
{
    storage
        .variables[storage.declarations[variable.index()]
                       .detail.variable_record()]
        .placeholder = declared.stored();
}

Type Context::constrained_placeholder(Type base, SpecializationIndex written)
{
    bool dependent = false;
    Specialization made = specialization(written);
    for (uint32_t i = 1; i < made.argument_count(); i++)
        dependent = dependent || is_dependent(made.argument(i));
    /* (the placeholder is the first argument, or a pack's first element) */
    if (made.argument(0).kind == TemplateArgumentKind::Pack) {
        Specialization among = elements(made.argument(0));
        for (uint32_t i = 1; i < among.argument_count(); i++)
            dependent = dependent || is_dependent(among.argument(i));
    }
    return Type::constrained_placeholder(storage, base, written, dependent);
}

void Context::deduce_return_type(Function function, Type deduced)
{
    auto &record = storage.functions[storage.declarations[function.index()]
                                         .detail.function_record()];
    rare_record(function).declared_return = record.return_type;
    record.return_type = deduced.stored();
    return_type = deduced;
    if (!Declaration(function).instantiated_from())
        substituted_types.found_otherwise();
}

void Context::complete_variable_type(Variable variable, Type completed)
{
    Storage::VariableRecord &record =
        storage.variables[storage.declarations[variable.index()]
                              .detail.variable_record()];
    record.type = completed.stored();
    record.completed_array = true;
}

Template
Context::declare_template(Location at, Name name, DeclarationKind templated,
                          const ScratchFrame<TemplateParameter> &parameters)
{
    TemplateParameterIndex first = storage.template_parameters.next();
    for (TemplateParameter parameter : parameters)
        storage.template_parameters.append(parameter);
    TemplateRecordIndex record = storage.templates.append(
        {.templated = templated, .first = first, .count = parameters.size()});
    Scope parameters_region = current;
    current = *current.enclosing();
    DeclarationIndex declared =
        declare(name, at,
                {.detail = DeclarationDetail::template_(record),
                 .defined = false,
                 .internal = false});
    current = parameters_region;
    return {storage, declared};
}

Template Context::declare_hidden_template(
    Scope target, Location at, Name name, DeclarationKind templated,
    const ScratchFrame<TemplateParameter> &parameters)
{
    TemplateParameterIndex first = storage.template_parameters.next();
    for (TemplateParameter parameter : parameters)
        storage.template_parameters.append(parameter);
    TemplateRecordIndex record = storage.templates.append(
        {.templated = templated, .first = first, .count = parameters.size()});
    DeclarationIndex declared = create(
        name, at, {.detail = DeclarationDetail::template_(record)}, target);
    hide(declared);
    return {storage, declared};
}

void Context::enclose_members(Class c, Scope around)
{
    Storage::ScopeRecord &members = storage.scopes[c.members().index()];
    members.enclosing = around.index();
    /* (asked before it has a member: no scope within it holds the answer
       of its earlier place) */
    members.in_template_parameters =
        storage.scopes[around.index()].in_template_parameters;
    /* (its member templates' parameters are below those around it) */
    members.template_levels = around.template_levels();
}

Scope Context::template_parameter_scope(
    const ScratchFrame<TemplateParameter> &parameters,
    Optional<uint16_t> levels, bool renames)
{
    Scope region(storage,
                 this->region(none_value, ScopeKind::TemplateParameters));
    storage.scopes[region.index()].template_levels =
        levels.value_or(current.template_levels() + 1);
    storage.scopes[region.index()].renames_parameters = renames;
    Restore<Scope> entered(current, region);
    for (TemplateParameter parameter : parameters) {
        if (!parameter.name)
            continue;
        /* (a template template-parameter's name finds its template) */
        if (parameter.template_) {
            declare_using(parameter.where,
                          Template(storage, *parameter.template_));
            continue;
        }
        declare(*parameter.name, parameter.where,
                {.detail = DeclarationDetail::template_parameter(
                     storage.template_parameters.append(parameter)),
                 .defined = true,
                 .internal = false});
    }
    return region;
}

Template Context::declare_template_parameter(
    Location at, Name name, const ScratchFrame<TemplateParameter> &parameters,
    TemplateParameterPosition position)
{
    Template declared = declare_hidden_template(
        current, at, name, DeclarationKind::Class, parameters);
    Storage::TemplateRecord &record = get_record(declared);
    record.is_parameter = true;
    record.position = position.packed();
    return declared;
}

void Context::set_obligations(Template of, uint32_t first)
{
    Storage::TemplateRecord &record = get_record(of);
    record.first_obligation = storage.obligations.next();
    record.obligation_count = obligations.size() - first;
    for (uint32_t i = first; i < obligations.size(); i++)
        storage.obligations.append({.type = obligations[i].type.stored(),
                                    .default_of = obligations[i].default_of});
}

Template Context::declare_partial_specialization(
    Template primary, Location at, Type written,
    const ScratchFrame<TemplateParameter> &parameters)
{
    TemplateParameterIndex first = storage.template_parameters.next();
    for (TemplateParameter parameter : parameters)
        storage.template_parameters.append(parameter);
    TemplateRecordIndex primary_record =
        storage.declarations[primary.index()].detail.template_record();
    Optional<DeclarationIndex> next =
        storage.templates[primary_record].first_partial;
    TemplateRecordIndex record =
        storage.templates.append({.templated = DeclarationKind::Class,
                                  .first = first,
                                  .count = parameters.size(),
                                  .next_partial = next,
                                  .partial_of = written.stored(),
                                  .partial = true});
    DeclarationIndex declared =
        create(primary.name(), at,
               {.detail = DeclarationDetail::template_(record),
                .defined = false,
                .internal = false},
               primary.scope());
    hide(declared);
    /* (the newest first: chosen by matching, in no order) */
    storage.templates[primary_record].first_partial = declared;
    gains(PrefixSearched::Kind::Partial, primary.index().hashed(),
          Declaration(storage, declared).watched());
    return {storage, declared};
}

void Context::instantiated_from(Declaration made, Declaration pattern)
{
    const DeclarationDetail &detail = storage.declarations[made.index()].detail;
    if (made.as_function())
        storage.functions[detail.function_record()].instantiated_from =
            pattern.index();
    else if (made.as_data_member() || made.as_variable())
        storage.variables[detail.variable_record()].instantiated_from =
            pattern.index();
    else if (made.as_template())
        storage.templates[detail.template_record()].instantiated_from =
            pattern.index();
    else if (made.as_class())
        storage.classes[detail.class_record()].instantiation_pattern =
            pattern.index();
    else if (made.as_enumeration())
        storage.enumerations[detail.enumeration_record()].instantiated_from =
            pattern.index();
    else if (made.as_enumerator())
        storage.enumerators[detail.enumerator_record()].instantiated_from =
            pattern.index();
}

void Context::instantiated_from_none(Declaration made)
{
    const DeclarationDetail &detail = storage.declarations[made.index()].detail;
    if (made.as_function())
        storage.functions[detail.function_record()].instantiated_from =
            none_value;
    else
        storage.templates[detail.template_record()].instantiated_from =
            none_value;
}

Type Context::unqualified(Type type)
{
    auto array = type.as_array();
    if (!array)
        return type.unqualified();
    if (!type.qualifiers().any())
        return type;
    Type element = unqualified(array->element());
    if (array->has_bound())
        return array_of(element, array->bound());
    if (array->is_variable())
        return variable_array_of(element, expression(array->variable_bound()));
    if (array->has_dependent_bound())
        return dependent_array_of(element,
                                  expression(array->dependent_bound()));
    return array_of(element, none_value);
}

/* (the children's places in a record of each kind, in their order) */
Expression Context::rebuilt(Expression e,
                            CheckedSpan<const Expression> operands, Type type,
                            Optional<Declaration> declaration)
{
    Storage::ExpressionRecord r = storage.expressions[e.index()];
    r.type = type.stored();
    r.lowering_nonconstant = false;
    /* [expr.type]/1, [expr.call]/14: a call whose dependent result type is a
       reference now is a glvalue of what it refers to */
    if (r.kind == ExpressionKind::Call ||
        r.kind == ExpressionKind::MemberCall ||
        r.kind == ExpressionKind::IndirectCall)
        if (auto reference = type.as_reference()) {
            r.category = ValueCategory::Xvalue;
            if (reference->is_lvalue() ||
                reference->referred().as_function_type())
                r.category = ValueCategory::Lvalue;
            r.type = reference->referred().stored();
        }
    auto shape = expression_shape(r);
    if (declaration && shape.declaration)
        *shape.declaration = declaration->index();
    check_element(operands.size() >= shape.field_count);
    for (uint32_t i = 0; i < shape.field_count; i++)
        *shape.fields[i] = operands[i].index();
    if (shape.list) {
        CheckedSpan<const Expression> tail(operands.data() + shape.field_count,
                                           operands.size() - shape.field_count);
        *shape.list = Run<ExpressionIndex>{};
        if (!tail.empty())
            *shape.list = listed(tail);
    } else {
        check_element(operands.size() == shape.field_count);
    }
    /* (a list is dependent as long as a clause is) */
    if (r.kind == ExpressionKind::BracedList) {
        r.type = Type::fundamental(FundamentalType::Void).stored();
        for (Expression clause : operands)
            if (clause.is_type_dependent())
                r.type = dependent_type().stored();
    }
    return {storage, storage.expressions.append(r)};
}

uint32_t Context::explicit_instantiation_count() const
{
    return static_cast<uint32_t>(explicit_instantiations.end() -
                                 explicit_instantiations.begin());
}

void Context::made_explicitly(Declaration made)
{
    explicit_instantiations.append(made.index());
    if (storage.watch)
        (*storage.watch).made_explicitly();
}

Declaration Context::explicit_instantiation(uint32_t i) const
{
    check_element(i < explicit_instantiation_count());
    if (i < explicit_order.size())
        i = explicit_order[i];
    return {storage, explicit_instantiations.begin()[i]};
}

void Context::redeclare_template(
    Template declared, const ScratchFrame<TemplateParameter> &parameters,
    bool definition)
{
    Storage::DeclarationRecord &d = storage.declarations[declared.index()];
    const Storage::TemplateRecord &t =
        storage.templates[d.detail.template_record()];
    check_element(parameters.size() == t.count);
    /* (the two lists in step) */
    for (auto [stored, parameter] : std::views::zip(
             storage.template_parameters.run(t.first, t.count), parameters)) {
        /* (the definition's names are the ones clang prints) */
        if (definition)
            stored.name = parameter.name;
        if (parameter.default_argument) {
            stored.default_argument = parameter.default_argument;
            stored.default_type = parameter.default_type;
            stored.default_template = parameter.default_template;
            stored.default_value = parameter.default_value;
        }
    }
    if (definition)
        d.defined = true;
    /* (a call whose deduction failed may have its default now) */
    substituted_types.found_otherwise();
}

Template Context::declare_member_template(Location at, Name name, Template from,
                                          Optional<Declaration> pattern)
{
    Optional<DeclarationIndex> with;
    if (pattern)
        with = pattern->index();
    const Storage::TemplateRecord &t =
        storage.templates[storage.declarations[from.index()]
                              .detail.template_record()];
    TemplateRecordIndex record =
        storage.templates.append({.templated = t.templated,
                                  .first = t.first,
                                  .count = t.count,
                                  .pattern = with});
    DeclarationIndex declared =
        declare(name, at,
                {.detail = DeclarationDetail::template_(record),
                 .defined = true,
                 .internal = false});
    return {storage, declared};
}

Template Context::declare_friend_template_instance(Scope target, Template from,
                                                   Declaration pattern)
{
    const Storage::TemplateRecord &t =
        storage.templates[storage.declarations[from.index()]
                              .detail.template_record()];
    TemplateRecordIndex record =
        storage.templates.append({.templated = t.templated,
                                  .first = t.first,
                                  .count = t.count,
                                  .pattern = pattern.index()});
    DeclarationIndex declared =
        create(from.name(), from.where(),
               {.detail = DeclarationDetail::template_(record),
                .defined = from.is_defined()},
               target);
    hide(declared);
    return {storage, declared};
}

Optional<Template> Context::friend_template(Scope region, Name name,
                                            DeclarationKind templated) const
{
    Optional<Template> found;
    for (DeclarationIndex i : friend_templates) {
        Template t(storage, i);
        if (t.is_hidden() && t.name() == name && t.scope() == region &&
            t.templated() == templated)
            found = t;
    }
    return found;
}

void Context::replace_template_parameters(
    Template declared, const ScratchFrame<TemplateParameter> &parameters)
{
    storage
        .templates[storage.declarations[declared.index()]
                       .detail.template_record()]
        .first = storage.template_parameters.next();
    for (TemplateParameter parameter : parameters)
        storage.template_parameters.append(parameter);
}

Class Context::declare_class(Location at, Name name, ClassKey key)
{
    /* (its region's owner is the class: the record follows) */
    DeclarationIndex declared = declare(
        name, at,
        {.detail = DeclarationDetail::class_type(storage.classes.next()),
         .defined = false,
         .internal = false});
    if (current.is_block())
        local_types.append(current.function(),
                           {.type = declared, .block = blocks.current});
    storage.classes.append(
        Storage::ClassRecord{.members = region(declared, ScopeKind::Class),
                             .key = key,
                             .first_base = storage.bases.next(),
                             .first_virtual_base = storage.bases.next()});
    return {storage, declared};
}

Enumeration Context::declare_enumeration(Location at, Name name, bool scoped,
                                         FundamentalType fixed,
                                         FundamentalType promotion)
{
    DeclarationIndex declared = declare(
        name, at,
        {.detail = DeclarationDetail::enumeration(storage.enumerations.next()),
         .defined = false,
         .internal = false});
    if (current.is_block())
        local_types.append(current.function(),
                           {.type = declared, .block = blocks.current});
    storage.enumerations.append(
        {.members = region(declared, ScopeKind::Enumeration),
         .first = none_value,
         .underlying = fixed,
         .promotion = promotion,
         .scoped = scoped,
         .fixed = fixed != FundamentalType::None});
    return {storage, declared};
}

Enumerator Context::declare_enumerator(Location at, Name name, Enumeration of,
                                       FundamentalType initial,
                                       ConstantValue value)
{
    /* ([dcl.enum]/5: before the closing brace its type is `initial`) */
    bool wide = has_two_words(initial);
    uint64_t kept = value.low;
    if (wide)
        kept = storage.wide_constants.intern(value);
    EnumeratorRecordIndex record =
        storage.enumerators.append({.enumeration = of.index(),
                                    .initial = initial,
                                    .wide = wide,
                                    .value = kept});
    DeclarationIndex made =
        declare(name, at,
                {.detail = DeclarationDetail::enumerator(record),
                 .defined = true,
                 .internal = false});
    Storage::EnumerationRecord &e =
        storage.enumerations[storage.declarations[of.index()]
                                 .detail.enumeration_record()];
    if (!e.first)
        e.first = made;
    e.count++;
    return {storage, made};
}

void Context::pattern_enumerator(Enumerator declared,
                                 Optional<Expression> initializer,
                                 bool dependent, bool fixed)
{
    Storage::EnumeratorRecord &e =
        storage.enumerators[storage.declarations[declared.index()]
                                .detail.enumerator_record()];
    if (initializer)
        e.initializer = initializer->index();
    e.dependent = dependent;
    Enumeration of = declared.enumeration();
    if (!dependent || fixed || of.is_dependent())
        return;
    storage
        .enumerations[storage.declarations[of.index()]
                          .detail.enumeration_record()]
        .dependent = true;
    storage.compound_types.depend_on(of.index());
}

void Context::redeclared_with_base(Enumeration of,
                                   const Enumeration::RedeclaredBase &base)
{
    RedeclaredBaseIndex made = storage.redeclared_bases.next();
    storage.redeclared_bases.append({.type = base.type.stored(),
                                     .where = base.where,
                                     .defines = base.defines,
                                     .next = none_value});
    Storage::EnumerationRecord &record =
        storage.enumerations[storage.declarations[of.index()]
                                 .detail.enumeration_record()];
    if (!record.redeclared_bases) {
        record.redeclared_bases = made;
        return;
    }
    RedeclaredBaseIndex last = *record.redeclared_bases;
    while (auto next = storage.redeclared_bases[last].next)
        last = *next;
    storage.redeclared_bases[last].next = made;
}

void Context::depend_on_base(Enumeration of, Type base, Location where)
{
    Storage::EnumerationRecord &record =
        storage.enumerations[storage.declarations[of.index()]
                                 .detail.enumeration_record()];
    record.dependent_base = base.stored();
    record.base_where = where;
    record.dependent = true;
    storage.compound_types.depend_on(of.index());
}

void Context::define_enumeration(Enumeration defined,
                                 const EnumerationCompletion &completed)
{
    storage.declarations[defined.index()].defined = true;
    Storage::EnumerationRecord &e =
        storage.enumerations[storage.declarations[defined.index()]
                                 .detail.enumeration_record()];
    e.underlying = completed.underlying;
    e.promotion = completed.promotion;
    e.value_bits = static_cast<uint8_t>(completed.value_bits);
    e.signed_values = completed.signed_values;
}

Property Context::declare_property(Location at, Name name, Type type,
                                   Optional<Name> get, Optional<Name> put)
{
    PropertyRecordIndex record = storage.properties.append(
        {.type = type.stored(), .get = get, .put = put});
    return Property(storage,
                    declare(name, at,
                            {.detail = DeclarationDetail::property(record),
                             .defined = true,
                             .internal = false}));
}

DataMember Context::declare_data_member(Location at, Name name, Type type,
                                        bool mutable_)
{
    VariableRecordIndex record =
        storage.variables.append({.type = type.stored(),
                                  .initializer = none_value,
                                  .mutable_ = mutable_});
    return DataMember(storage,
                      declare(name, at,
                              {.detail = DeclarationDetail::data_member(record),
                               .defined = true,
                               .internal = false}));
}

/* [class.bit]/1: its value has no more bits than its type */
void Context::make_bit_field(DataMember member, uint32_t declared)
{
    uint64_t width = std::min<uint32_t>(declared, 0xffffff);
    if (!member.type().is_dependent())
        if (auto natural = layout(member.type()))
            width = std::min(width, natural->size * 8);
    if (declared > width)
        member.add_symbol_attributes(*this, {.declared_width = declared});
    storage
        .variables[storage.declarations[member.index()]
                       .detail.variable_record()]
        .bit_width = static_cast<uint32_t>(width) & 0xffffff;
}

void Context::declare_unnamed_bit_field(Class of, const UnnamedBitField &field)
{
    UnnamedBitFieldRecord record{.type = field.type.stored(),
                                 .before = storage.declarations.next(),
                                 .alignment = field.alignment,
                                 .width = field.width,
                                 .packed = field.packed,
                                 .next = storage.unnamed_bit_fields.next(),
                                 .dependent_width = field.dependent_width};
    auto added = storage.unnamed_bit_fields.append(record);
    Storage::ClassRecord &c = get_record(of);
    if (auto last = c.last_unnamed_bit_field) {
        storage.unnamed_bit_fields[added].next =
            storage.unnamed_bit_fields[*last].next;
        storage.unnamed_bit_fields[*last].next = added;
    }
    c.last_unnamed_bit_field = added;
}

void Context::name_for_linkage(Declaration unnamed, Name name)
{
    storage.declarations[unnamed.index()].name = name;
}

void Context::declarator_names(Type declared, Name name)
{
    Optional<Declaration> unnamed;
    if (auto c = declared.as_class())
        unnamed = *c;
    if (auto enumeration = declared.as_enumeration())
        unnamed = *enumeration;
    if (unnamed && unnamed->name() == Name(0) && !(name == Name(0)))
        declarator_named.try_emplace(unnamed->index(), name);
}

Optional<Name> Context::named_after(Declaration unnamed) const
{
    if (auto found = declarator_named.find(unnamed.index());
        found != declarator_named.end())
        return found->second;
    if (auto from = unnamed.instantiated_from())
        return named_after(*from);
    return none_value;
}

uint32_t Context::unit_number(Declaration unnamed) const
{
    if (auto asked = unit_numbers.find(unnamed.index());
        asked != unit_numbers.end())
        return asked->second;
    /* (each counts among the unit's) */
    uint32_t number = unit_numbered++;
    if (auto function = unnamed.scope().function()) {
        number = numbered_in[function->index()]++;
    }
    unit_numbers.insert_or_assign(unnamed.index(), number);
    return number;
}

static Type ultimate_element(Type type)
{
    return type.element_type().unqualified();
}

uint32_t Context::weakest_alignment(Type type, uint32_t natural) const
{
    Type element = ultimate_element(type);
    for (const auto &weaker : realigned)
        if (ultimate_element(Type::bound(storage, weaker.type)) == element)
            natural = std::min(natural, weaker.alignment);
    return natural;
}

bool Context::has_realigned(Type type) const
{
    /* (an alignment is below 2^32) */
    return weakest_alignment(type, UINT32_MAX) != UINT32_MAX;
}

void Context::carry_alignment(Type type, Carried by)
{
    if (!carries_alignment(type, by))
        carried.append({.type = ultimate_element(type).stored(), .by = by});
}

bool Context::pointer_carries_alignment(Type type) const
{
    auto pointer = type.as_pointer();
    return pointer &&
           (carries_alignment(pointer->pointee(), Carried::Pointee) ||
            carries_alignment(type.unqualified(), Carried::Cast));
}

void Context::carry_pointer(Type type)
{
    type = type.without_reference();
    if (auto pointer = type.as_pointer();
        pointer && has_realigned(pointer->pointee()))
        carry_alignment(pointer->pointee(), Carried::Pointee);
}

bool Context::carries_alignment(Type type, Carried by) const
{
    Type element = ultimate_element(type);
    uint32_t found = 0;
    for (const auto &one : carried)
        if (one.by == by && Type::bound(storage, one.type) == element)
            found++;
    return found != 0;
}

/* the next binding of the structured binding declaration that `after`, its
   variable or a binding, is of */
static Optional<Variable> next_binding(Variable after)
{
    for (Declaration next : Declaration(after).scope().members_after(after)) {
        auto variable = next.as_variable();
        if (variable && variable->binding())
            return variable;
        if (!variable || !variable->held_binding())
            break;
    }
    return none_value;
}

/* the variable of a structured binding declaration (none: another entity) */
static Optional<Variable> bound_variable(Declaration entity)
{
    auto variable = entity.as_variable();
    if (!variable || variable->binding() || variable->held_binding() ||
        !next_binding(*variable))
        return none_value;
    return variable;
}

bool Context::is_bound_variable(Declaration entity)
{
    return bound_variable(entity).has_value();
}

/* the name of the first named data member of the anonymous union `c`, one of
   an anonymous struct or union in it in its place */
static Optional<Name> first_member_name(Class c)
{
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (!(member->name() == Name(0)))
            return member->name();
        if (auto inner = member->anonymous_class())
            if (auto name = first_member_name(*inner))
                return name;
    }
    return none_value;
}

/* [impl.clang]: an anonymous union variable has its first named member's
   name */
Name Context::symbol_name(Declaration entity)
{
    auto variable = entity.as_variable();
    if (!variable)
        return entity.name();
    if (auto binding = variable->held_binding())
        return Declaration(*binding).name();
    if (!(entity.name() == Name(0)))
        return entity.name();
    auto union_ = variable->type().as_class();
    if (!union_ || !union_->anonymous_object())
        return entity.name();
    return first_member_name(*union_).value_or(Name(0));
}

/* [abi:mangle.name]: whether a block's entities have one name in a symbol:
   for the variables of structured binding declarations, that of all of
   their bindings */
bool Context::same_symbol_name(Declaration left, Declaration right)
{
    if (!(symbol_name(left) == symbol_name(right)))
        return false;
    /* (a binding is no object, and has no symbol) */
    for (Declaration one : {left, right})
        if (auto variable = one.as_variable(); variable && variable->binding())
            return false;
    auto one = bound_variable(left);
    auto other = bound_variable(right);
    while (one && other) {
        one = next_binding(*one);
        other = next_binding(*other);
        if (one && other &&
            !(Declaration(*one).name() == Declaration(*other).name()))
            return false;
    }
    return one.has_value() == other.has_value();
}

uint32_t Context::local_unit_number(Declaration local) const
{
    uint32_t number = 0;
    auto function = local.scope().function();
    for (DeclarationIndex asked : local_unit_numbers.of(function)) {
        if (asked == local.index())
            return number;
        if (same_symbol_name(Declaration(storage, asked), local))
            number++;
    }
    local_unit_numbers.append(function, local.index());
    return number;
}

uint32_t Context::local_number(Declaration local, bool entities) const
{
    /* (an instantiation's as its template's) */
    if (auto from = local.instantiated_from())
        return local_number(*from, entities);
    uint32_t number = 0;
    uint32_t declared = 0;
    for (BlockType at : local_types.of(local.scope().function())) {
        if (entities && at.again)
            continue;
        if (at.type == local.index() && !at.redundant)
            number = declared;
        if (same_symbol_name(Declaration(storage, at.type), local))
            declared++;
    }
    return number;
}

Declaration Context::declare_type_alias(Location at, Name name, Type type)
{
    VariableRecordIndex record = storage.variables.append(
        {.type = type.stored(), .initializer = none_value});
    Declaration alias{storage,
                      declare(name, at,
                              {.detail = DeclarationDetail::type_alias(record),
                               .defined = true,
                               .internal = false})};
    /* (the first is the one the decltype is written in) */
    if (scope().kind() == ScopeKind::Class && type.as_dependent_decltype() &&
        !alias_naming(type))
        named_in_alias(type, alias);
    return alias;
}

Declaration Context::declare_unresolved_using(Location at, Name name)
{
    return {storage, declare(name, at,
                             {.detail = DeclarationDetail::unresolved_using(),
                              .defined = true,
                              .internal = false})};
}

void Context::keep_static_assert(Location at, MemberAssertion assertion)
{
    /* (each specialization reads the declaration again) */
    if (assertion.written)
        assertion.written =
            kept_syntax(SyntaxElement(SyntaxRef(NodeIndex(assertion.written))))
                .index()
                .index();
    VariableRecordIndex record =
        storage.variables.append({.type = assertion.condition.type().stored(),
                                  .initializer = assertion.condition.index(),
                                  .value = assertion.written});
    declare(Name(0), at,
            {.detail = DeclarationDetail::static_assertion(record),
             .defined = true,
             .internal = false});
}

void Context::keep_friend(Location at, DependentFriend friend_,
                          CheckedSpan<const TemplateArgument> arguments)
{
    friend_.arguments = arguments.size();
    /* (befriend_named reads the declarator-id again) */
    if (!friend_.written_token)
        friend_.written =
            kept_syntax(SyntaxElement(SyntaxRef(NodeIndex(friend_.written))))
                .index()
                .index();
    Run<TemplateArgument> run{.first = storage.template_arguments.next(),
                              .count = friend_.arguments};
    for (const TemplateArgument &argument : arguments)
        storage.template_arguments.append(argument);
    DependentFriendRecord record{.written = friend_.written,
                                 .arguments = run,
                                 .written_token = friend_.written_token,
                                 .qualified = friend_.qualified,
                                 .inline_ = friend_.inline_};
    if (friend_.type)
        record.type = friend_.type->stored();
    if (friend_.qualifier)
        record.qualifier = friend_.qualifier->stored();
    if (friend_.pattern)
        record.pattern = friend_.pattern->index();
    if (friend_.region)
        record.region = friend_.region->index();
    declare(Name(0), at,
            {.detail = DeclarationDetail::friend_declaration(
                 storage.dependent_friends.append(record)),
             .defined = true,
             .internal = false});
}

Function Context::friend_pattern(Scope target, Location at, Name name,
                                 Type returns, FunctionParameters parameters,
                                 ConstexprKind constexpr_kind)
{
    FunctionRecordIndex record =
        function_record(returns, parameters, false, constexpr_kind);
    return {storage,
            create(name, at, {.detail = DeclarationDetail::function(record)},
                   target)};
}

Declaration Context::declare_base_using(Location at, Name name,
                                        BaseUsing using_)
{
    uint64_t flags = 0;
    if (using_.typename_)
        flags |= 1;
    if (using_.constructors)
        flags |= 2;
    if (using_.resolved)
        flags |= 4;
    if (using_.if_exists)
        flags |= 8;
    VariableRecordIndex record =
        storage.variables.append({.type = using_.qualifier.stored(),
                                  .initializer = none_value,
                                  .value = flags});
    return {storage, declare(name, at,
                             {.detail = DeclarationDetail::base_using(record),
                              .defined = true,
                              .internal = false})};
}

bool Context::first_in_class(const ClassUsing &one)
{
    for (uint32_t i = class_usings.size(); i-- > 0;) {
        const ClassUsing &earlier = class_usings[i];
        /* (an enclosing class's, or one's before it) */
        if (earlier.of.precedes(one.of))
            break;
        if (earlier.of == one.of && earlier.name == one.name &&
            earlier.qualifier == one.qualifier &&
            earlier.typename_ == one.typename_)
            return false;
    }
    class_usings.append(one);
    return true;
}

void Context::hide_using(Declaration introduction)
{
    storage.declarations[introduction.index()].hidden = true;
}

void Context::add_base(Class derived, Class base, MemberAccess access,
                       Location where, bool virtual_)
{
    Storage::ClassRecord &record =
        storage.classes[storage.declarations[derived.index()]
                            .detail.class_record()];
    /* (a class's bases are one run.  Completing a later base-specifier's
       class may instantiate one with bases of its own, [temp.inst]/1.1,
       which end up behind this run: the run is then made again after
       them) */
    BaseIndex first = record.first_base;
    if (record.base_count == 0) {
        record.first_base = storage.bases.next();
    } else if (first.after(record.base_count) != storage.bases.next()) {
        record.first_base = storage.bases.next();
        for (uint32_t k = 0; k < record.base_count; k++) {
            BaseRecord earlier = storage.bases[first.after(k)];
            storage.bases.append(earlier);
        }
    }
    /* [class.virtual]/1: a class that inherits a virtual function is
       polymorphic */
    record.polymorphic = record.polymorphic || base.is_polymorphic();
    storage.bases.append({.base = base.index(),
                          .where = where,
                          .access = access,
                          .virtual_ = virtual_,
                          .offset = 0});
    record.base_count++;
}

/* (a base's own virtual bases are a run already, in its preorder) */
void Context::bases_complete(Class derived)
{
    auto &record = get_record(derived);
    record.first_virtual_base = storage.bases.next();
    record.virtual_base_count = 0;
    BaseList direct = derived.bases();
    if (direct.empty())
        return;
    auto add = [&](BaseClass base) {
        if (derived.virtual_base(base.base))
            return;
        storage.bases.append({.base = base.base.index(),
                              .where = base.where,
                              .access = base.access,
                              .virtual_ = true,
                              .offset = 0});
        record.virtual_base_count++;
    };
    for (BaseClass base : direct) {
        if (base.virtual_)
            add(base);
        for (BaseClass inner : base.base.virtual_bases())
            add(inner);
    }
    if (microsoft_layout()) {
        for (BaseClass base : direct)
            if (!record.primary_base && !base.virtual_ &&
                base.base.has_leading_table_pointer())
                record.primary_base = base.base.index();
        return;
    }
    auto primary = primary_base_of(derived, pointer_layout().size);
    if (!primary)
        return;
    record.primary_base = primary->base.index();
    record.primary_virtual = primary->virtual_;
}

void Context::defined_with_key(Class defined, ClassKey key)
{
    storage.classes[storage.declarations[defined.index()].detail.class_record()]
        .key = key;
}

/* [class.prop]/9 ([meta.unary.prop] is_empty): each base's and member's
   class is complete before it, so its answer is already known */
static bool holds_nothing(Class c)
{
    if (c.is_dynamic() ||
        (c.data_member_access() && !c.has_overlapping_members()))
        return false;
    /* ([impl.clang]: an unnamed bit-field of a width takes bits) */
    bool empty = !c.has_unnamed_bits();
    for (BaseClass direct : c.bases())
        empty = empty && direct.base.is_empty();
    /* ([impl.clang]: a member that takes no bytes of its own) */
    if (c.data_member_access())
        for (Declaration d : c.members())
            if (auto member = d.as_data_member())
                empty = empty && member->is_overlapping() &&
                        member->type().as_class()->is_empty();
    return empty;
}

/* the class being defined whose layout the virtual table slots of `c` await:
   the innermost one `c` is nested in, or a base class's */
Optional<DeclarationIndex> Context::slots_awaiting(Class c)
{
    for (Optional<Scope> at = c.members().enclosing(); at; at = at->enclosing())
        if (auto owner = at->owner();
            owner && owner->as_class() && !owner->is_defined())
            return owner->index();
    for (BaseClass direct : c.bases())
        if (auto known = slots_await.find(direct.base.index());
            known != slots_await.end() && known->second)
            return known->second;
    return none_value;
}

bool Context::assign_slots(Class c)
{
    VtableSlots slots = assign_vtable_slots(*this, c);
    auto awaited = slots_awaiting(c);
    Storage::ClassRecord &record = get_record(c);
    record.vtable_functions = slots.functions;
    record.destructor_slot = slots.destructor;
    if (awaited)
        slots_awaited.insert(*awaited);
    if (awaited || slots_await.contains(c.index()))
        slots_await.insert_or_assign(c.index(), awaited);
    return awaited.has_value();
}

void Context::virtual_assignments_declared(Class defined)
{
    (void)assign_slots(defined);
    get_record(defined).abstract = contains_pure_overrider(defined);
}

void Context::settle_vtable_slots(Class laid_out)
{
    OwnedArray<DeclarationIndex> still;
    /* (a base class was defined, so appended, before its derived ones) */
    for (DeclarationIndex each : awaiting_enclosing_layout) {
        Class c = *Declaration(storage, each).as_class();
        bool awaits_other = *slots_await.find(each)->second != laid_out.index();
        if (awaits_other || assign_slots(c))
            still.append(each);
    }
    awaiting_enclosing_layout = std::move(still);
}

void Context::define_class(Class defined)
{
    substituted_types.found_otherwise();
    storage.declarations[defined.index()].defined = true;
    /* (declared in another, its definition is this unit's) */
    if (storage.module_units.several)
        storage.module_units.share(defined.index(),
                                   storage.module_units.current(), exporting);
    get_record(defined).empty = holds_nothing(defined);
    /* (a member refused: no layout, so nothing reads a wrong one) */
    if (!get_record(defined).member_refused) {
        if (microsoft_layout())
            MicrosoftClassLayout(*this, defined).run();
        else
            ClassLayout(*this, defined).run();
    }
    if (defined.is_polymorphic() && assign_slots(defined))
        awaiting_enclosing_layout.append(defined.index());
    if (slots_awaited.contains(defined.index()))
        settle_vtable_slots(defined);
    uint32_t unions = count_union_objects(defined);
    Storage::ClassRecord &record = get_record(defined);
    record.union_objects = unions;
    record.fundamental_type_info =
        Declaration(defined).name() == library_names().fundamental_type_info;
}

bool Context::in_definition_of(Class c) const
{
    for (Optional<Scope> from : {Optional<Scope>(current), concept_asked})
        for (Optional<Scope> at = from; at; at = at->enclosing())
            if (auto owner = at->owner(); owner && *owner == Declaration(c))
                return true;
    return false;
}

Scope Context::parameter_region()
{
    return {storage, region(none_value, ScopeKind::FunctionParameters)};
}

ExceptionSpecificationIndex
Context::exception_specification(const ExceptionSpecification &known)
{
    return storage.exception_specifications.append(known);
}

void Context::set_exception_specification(ExceptionSpecificationIndex at,
                                          const ExceptionSpecification &known)
{
    storage.exception_specifications[at] = known;
}

EnableIfIndex Context::enable_if(EnableIf made, bool first_of_its_kind)
{
    if (first_of_its_kind) {
        made.same = storage.enable_ifs.next();
        made.other = storage.last_condition;
        storage.last_condition = made.same;
    }
    return storage.enable_ifs.append(made);
}

void Context::replace_enable_if(EnableIfIndex at, const EnableIf &made)
{
    storage.enable_ifs[at] = made;
}

void Context::set_conditions(Function function, EnableIfIndex first)
{
    Storage::FunctionRecord &record = get_record(function);
    record.parameters.conditions = first;
    record.definition_parameters.conditions = first;
}

LockAttributes Context::keep_lock_attribute(const LockAttribute &made)
{
    lock_attributes.append(made);
    return {.first = lock_attributes.size() - 1, .count = 1};
}

CheckedSpan<const LockAttribute>
Context::lock_attributes_of(Declaration d) const
{
    LockAttributes of = d.symbol_attributes().locks;
    if (!of.count)
        return {};
    return {&lock_attributes[of.first], of.count};
}

CheckedSpan<const LockAttribute::Named>
Context::locks_named(const LockAttribute &a) const
{
    if (!a.count)
        return {};
    return {&named_locks[a.first], a.count};
}

void Context::set_locks_named(Declaration of, uint32_t i, LockAttribute a,
                              const ScratchFrame<LockAttribute::Named> &found)
{
    a.first = named_locks.size();
    a.count = found.size();
    for (LockAttribute::Named named : found)
        named_locks.append(named);
    lock_attributes[of.symbol_attributes().locks.first + i] = a;
}

void Context::set_diagnoses(Function function, EnableIfIndex first)
{
    Storage::FunctionRecord &record = get_record(function);
    record.parameters.diagnoses = first;
    record.definition_parameters.diagnoses = first;
}

void Context::set_symbol_attributes(Declaration entity,
                                    const SymbolAttributes &asked)
{
    const DeclarationDetail &detail = get_declaration(entity).detail;
    if (entity.kind() == DeclarationKind::Function)
        rare_record(*entity.as_function()).symbol =
            storage.symbol_attributes.append(asked);
    else if (entity.kind() == DeclarationKind::Variable ||
             entity.kind() == DeclarationKind::DataMember ||
             entity.kind() == DeclarationKind::TypeAlias)
        storage.variables[detail.variable_record()].symbol =
            storage.symbol_attributes.append(asked);
    else if (entity.kind() == DeclarationKind::Class)
        storage.classes[detail.class_record()].attributes =
            storage.symbol_attributes.append(asked);
    else if (entity.kind() == DeclarationKind::Enumeration)
        storage.enumerations[detail.enumeration_record()].attributes =
            storage.symbol_attributes.append(asked);
    else if (entity.kind() == DeclarationKind::Enumerator)
        storage.enumerators[detail.enumerator_record()].attributes =
            storage.symbol_attributes.append(asked);
    else if (entity.kind() == DeclarationKind::Namespace)
        storage.namespaces[detail.namespace_record()].attributes =
            storage.symbol_attributes.append(asked);
    else if (entity.kind() == DeclarationKind::Template)
        storage.templates[detail.template_record()].attributes =
            storage.symbol_attributes.append(asked);
    if (asked.visibility != SymbolVisibility::Unsaid &&
        asked.visibility != SymbolVisibility::Default) {
        visibility_asked = true;
        if (storage.watch)
            visibility_places.append(entity.where());
    }
    if (!asked.alias_alignment)
        return;
    Optional<Type> named;
    if (entity.kind() == DeclarationKind::TypeAlias)
        named = *entity.as_type_alias();
    else if (entity.kind() == DeclarationKind::Class)
        named = Type::of_class(entity);
    else if (auto enumeration = entity.as_enumeration())
        named = Type::of_enumeration(*enumeration);
    if (!named)
        return;
    /* (one that says the type's own alignment again changes nothing, in a
       packed class either: [impl.clang]) */
    if (!named->is_dependent())
        if (auto natural = layout(*named);
            natural && natural->alignment == asked.alias_alignment)
            return;
    realigned.append(
        {.type = named->stored(), .alignment = asked.alias_alignment});
}

/* [ext:gnu_vector_size] the elements' bytes, rounded up to a power of two
   ([impl.clang]: vector_size(3) is 4 bytes); [ext:clang_ext_vector_type]
   likewise, of bool a bit per element; aligned to the size, which AArch64
   caps at 16 (vector-layout.h) */
Optional<ObjectLayout> Context::vector_layout(VectorType vector) const
{
    if (vector.has_dependent_size() || vector.element().is_dependent())
        return none_value;
    auto element = layout(vector.element());
    if (!element)
        return none_value;
    uint64_t bytes = element->size * vector.lanes();
    if (is_bool_vector(vector))
        bytes = (uint64_t{vector.lanes()} + 7) / 8;
    if (bytes > (uint64_t{1} << 28))
        return none_value;
    auto size = static_cast<uint32_t>(std::bit_ceil(bytes));
    return ObjectLayout{
        .size = size,
        .alignment = vector_alignment(size, vector_alignment_uncapped())};
}

bool Context::vector_bits_convert(Type from, Type to) const
{
    auto x = from.as_vector();
    auto y = to.as_vector();
    if (!x || !y || (x->is_extended() && y->is_extended()) ||
        is_bool_vector(*x) || is_bool_vector(*y))
        return false;
    auto a = layout(x->element());
    auto b = layout(y->element());
    if (!a || !b || a->size * x->lanes() != b->size * y->lanes())
        return false;
    if (x->element() == y->element() && x->lanes() == y->lanes())
        return true;
    switch (vector_conversions()) {
    case frontend::VectorConversions::All:
        return true;
    case frontend::VectorConversions::Integer:
        return x->element().is_integral() && y->element().is_integral();
    case frontend::VectorConversions::None:
        return false;
    }
    return false;
}

/* [impl.clang] Microsoft's inheritance model of a class without virtual
   bases: multiple where an adjustment of `this` may be needed */
bool Context::multiple_inheritance_model(Class c)
{
    Class at = c;
    while (!at.bases().empty()) {
        uint32_t count = 0;
        Optional<Class> only;
        for (BaseClass base : at.bases()) {
            only = base.base;
            count++;
        }
        if (count > 1 || (at.is_polymorphic() && !only->is_polymorphic()))
            return true;
        at = *only;
    }
    return false;
}

/* [impl.clang]: a pointer to data member is an int's offset; to
   member function, a pointer, and under multiple inheritance an adjustment
   beside it.  A class has its model from its base-clause on, in its own
   definition too.  One with virtual bases or only declared has other models,
   not laid out yet */
Optional<ObjectLayout>
Context::microsoft_member_pointer_layout(MemberPointerType member) const
{
    auto of = member.class_type().as_class();
    if (!of || of->has_virtual_bases() ||
        (!of->is_defined() && !in_definition_of(*of)))
        return none_value;
    if (!member.to_function())
        return ObjectLayout{.size = 4, .alignment = 4};
    ObjectLayout word = pointer_layout();
    if (multiple_inheritance_model(*of))
        word.size *= 2;
    return word;
}

Optional<ObjectLayout> Context::member_object_layout(Type type) const
{
    if (!type.is_array_of_unknown_bound())
        return layout(type);
    auto element = layout(type.as_array()->element());
    if (!element)
        return none_value;
    return ObjectLayout{.size = 0, .alignment = element->alignment};
}

Optional<uint64_t> Context::flexible_extent(Type type,
                                            Expression initializer) const
{
    auto c = type.as_class();
    if (!c || !c->has_flexible_array_member() || c->key() == ClassKey::Union ||
        initializer.kind() != ExpressionKind::Aggregate)
        return none_value;
    Optional<uint64_t> found;
    AggregateElements elements(*c, initializer);
    while (auto element = elements.next()) {
        if (!element->member)
            continue;
        auto array = element->member->type().as_array();
        if (!array || array->has_bound())
            continue;
        auto made = element->initializer.type().as_array();
        auto one = layout(array->element());
        if (!made || !made->has_bound() || !made->bound() || !one)
            continue;
        found = element->offset + made->bound() * one->size;
    }
    return found;
}

bool Context::involves_narrow_pointer(Type type) const
{
    if (!storage.narrow_pointers)
        return false;
    while (type.qualifiers().space != CvQualifiers::narrow) {
        if (auto pointer = type.as_pointer())
            type = pointer->pointee();
        else if (auto reference = type.as_reference())
            type = reference->referred();
        else if (auto array = type.as_array())
            type = array->element();
        else if (auto member = type.as_member_pointer())
            type = member->member_type();
        else
            return false;
    }
    return true;
}

bool Context::array_fits(Type element, common::UInt128 n) const
{
    constexpr uint64_t too_large = uint64_t{1} << 61;
    if (n >= too_large)
        return false;
    uint64_t size = 1;
    if (!element.is_dependent())
        if (auto known = layout(element))
            size = known->size;
    return !size || n <= (too_large - 1) / size;
}

Optional<ObjectLayout> Context::layout(Type type) const
{
    if (type.is_narrow_pointer())
        return ObjectLayout{.size = 4, .alignment = 4};
    if (type.as_pointer() || type.as_reference() || type.as_block_pointer())
        return pointer_layout();
    /* [abi:member-pointers]: a pointer to data member is a ptrdiff_t; to
       member function, "a pair" of a pointer or slot and an adjustment */
    if (auto member = type.as_member_pointer()) {
        if (microsoft_layout())
            return microsoft_member_pointer_layout(*member);
        ObjectLayout word = pointer_layout();
        if (member->to_function())
            word.size *= 2;
        return word;
    }
    /* [ext:gnu_complex]: the real part, then the imaginary */
    if (auto complex = type.as_complex()) {
        auto part = fundamental_layout(complex->part().representation());
        if (!part)
            return none_value;
        return ObjectLayout{.size = 2 * part->size,
                            .alignment = part->alignment};
    }
    if (auto vector = type.as_vector())
        return vector_layout(*vector);
    /* [ext:clang_matrix_type]: laid out as an array of its elements, column
       by column */
    if (auto column = type.matrix_column()) {
        auto one = layout(*column);
        if (!one)
            return none_value;
        return ObjectLayout{.size = one->size * type.matrix_columns(),
                            .alignment = one->alignment};
    }
    /* [ext:clang_atomic] [impl.clang]: T's size rounded up to a power of
       two, at least a byte, and aligned to it, up to the 16 bytes an
       atomic operation may be wide; a larger one is laid out as T is */
    if (auto atomic = type.as_atomic()) {
        auto value = layout(atomic->value());
        if (!value)
            return none_value;
        if (value->size > 16)
            return value;
        uint64_t size = std::bit_ceil(value->size);
        if (!value->size)
            size = 1;
        return ObjectLayout{.size = size,
                            .alignment = static_cast<uint32_t>(size)};
    }
    if (auto array = type.as_array()) {
        if (!array->has_bound() || array->is_variable())
            return none_value;
        auto element = layout(array->element());
        if (!element)
            return none_value;
        return ObjectLayout{.size = element->size * array->bound(),
                            .alignment = element->alignment};
    }
    if (auto class_ = type.as_class()) {
        if (!class_->is_defined() || !class_->alignment())
            return none_value;
        return ObjectLayout{.size = class_->size(),
                            .alignment = class_->alignment()};
    }
    if (type.as_function_type())
        return none_value;
    /* [impl.clang]: an object of a sizeless type has room for the largest
       vector length, 256 bytes; no program can ask for its size */
    if (type.is_scalable()) {
        if (type.is_scalable_predicate())
            return ObjectLayout{.size = 32, .alignment = 2};
        if (type.is_scalable_pair())
            return ObjectLayout{.size = 512, .alignment = 16};
        return ObjectLayout{.size = 256, .alignment = 16};
    }
    return fundamental_layout(type.representation());
}

void Context::member_accessed(Declaration member, MemberAccess access,
                              bool written)
{
    /* (8: written, the bit beside the access's) */
    auto bits = static_cast<uint8_t>(access);
    if (written)
        bits |= 8;
    storage.declarations[member.index()].access = bits;
}

void Context::data_member_accessed(Class c, MemberAccess access)
{
    storage.classes[storage.declarations[c.index()].detail.class_record()]
        .data_member_access |= static_cast<uint8_t>(access);
}

Type Context::builtin_va_list(Location at)
{
    VaListForm form = va_list_form();
    if (form == VaListForm::CharPointer)
        return pointer_to(Type::fundamental(FundamentalType::Char));
    if (!va_list_class)
        va_list_class = declare_va_list_class(at, form);
    Type record = Type::of_class(*va_list_class);
    if (form == VaListForm::TagArray)
        return array_of(record, Optional<uint64_t>(1u));
    return record;
}

Namespace Context::std_namespace(Location at)
{
    Name std_name = name_of("std");
    if (auto found = global.find(std_name))
        if (auto declared = found->as_namespace())
            return *declared;
    if (implicit_std)
        return *implicit_std;
    DeclarationIndex declared = create(
        std_name, at,
        {.detail = DeclarationDetail::namespace_(storage.namespaces.next()),
         .defined = true,
         .internal = false},
        global);
    storage.namespaces.append(
        {.members = region(declared, ScopeKind::Namespace),
         .inline_ = false,
         .std_ = true});
    hide(declared);
    implicit_std = Namespace(storage, declared);
    return *implicit_std;
}

/* [impl.clang]: x86-64 System V's (its ABI, "Variable Argument Lists") and
   AAPCS64's (its "Variable argument lists") members */
Class Context::declare_va_list_class(Location at, VaListForm form)
{
    Scope outer = current;
    current = global;
    bool language = c_language;
    c_language = false;
    Scope target = global;
    if (form == VaListForm::Struct) {
        target = std_namespace(at).members();
    }
    const char *tag = "__va_list_tag";
    FundamentalType offset_type = FundamentalType::UnsignedInt;
    if (form == VaListForm::Struct) {
        tag = "__va_list";
        offset_type = FundamentalType::Int;
    }
    Class made =
        declare_hidden_class(target, at, name_of(tag), ClassKey::Struct);
    current = made.members();
    Type address = pointer_to(Type::fundamental(FundamentalType::Void));
    Type offset = Type::fundamental(offset_type);
    auto member = [&](const char *spelled, Type type) {
        (void)declare_data_member(at, name_of(spelled), type, false);
        data_member_accessed(made, MemberAccess::Public);
    };
    if (form == VaListForm::Struct) {
        member("__stack", address);
        member("__gr_top", address);
        member("__vr_top", address);
        member("__gr_offs", offset);
        member("__vr_offs", offset);
    } else {
        member("gp_offset", offset);
        member("fp_offset", offset);
        member("overflow_arg_area", address);
        member("reg_save_area", address);
    }
    define_class(made);
    made.record_properties(*this, {.standard_layout = true,
                                   .constexpr_destructor = true,
                                   .literal = true,
                                   .structural = true});
    current = outer;
    c_language = language;
    return made;
}

Namespace Context::declare_namespace(Location at, Name name, bool inline_)
{
    if (implicit_std && current.index() == global.index() &&
        name == implicit_std->name()) {
        Namespace revealed = *implicit_std;
        implicit_std = none_value;
        reveal(revealed);
        return revealed;
    }
    /* (its region's owner is the namespace: the record follows) */
    DeclarationIndex declared = declare(
        name, at,
        {.detail = DeclarationDetail::namespace_(storage.namespaces.next()),
         .defined = true,
         .internal = false});
    storage.namespaces.append(
        {.members = region(declared, ScopeKind::Namespace),
         .inline_ = inline_,
         .std_ = current.is_global() && name == library_names().std_});
    /* (last of its scope's inline namespaces) */
    if (inline_) {
        auto last = current.first_inline_namespace();
        while (last && last->next_inline())
            last = last->next_inline();
        if (last)
            storage
                .namespaces[storage.declarations[last->index()]
                                .detail.namespace_record()]
                .next_inline = declared;
        else
            storage.scopes[current.index()].inline_namespaces = declared;
    }
    return {storage, declared};
}

} // namespace cplusplus::sema

namespace cplusplus::sema
{

/* the declarator-id of `d`: its first identifier but an attribute's or a
   nested-name-specifier's, ahead of its parameters, bound and trailing
   return type (false: none, an operator's) */
bool Context::name_refused(SyntaxElement d, Lost lost)
{
    if (!d)
        return false;
    if (d.is_identifier() && lost.redeclares) {
        share_name(name(d));
        return true;
    }
    if (d.is_identifier()) {
        bool ill_formed = lost.why == Failure::Diagnosed;
        uint32_t origin = last_refusal();
        if (ill_formed)
            origin = last_report();
        refused_names.append(
            {.scope = current.index(),
             .name = name(d),
             .origin = origin,
             .ill_formed_template = lost.of_template && ill_formed});
        return true;
    }
    if (d.is_token() || AttributeSpecifierSeq::accepts(d.kind()) ||
        NestedNameSpecifier::accepts(d.kind()) ||
        Initializer::accepts(d.kind()))
        return false;
    for (SyntaxElement child : d.elements()) {
        /* (an unnamed bit-field's width follows) */
        if (child.is(PreprocessingOpOrPunc::Colon))
            return false;
        if (name_refused(child, lost))
            return true;
    }
    return false;
}

/*
 * The names `e`, a refused declaration, would declare: its declarators'
 * and those of the classes, enumerations, enumerators, aliases, concepts,
 * namespaces and using-declarators it introduces; not the names it only
 * uses, whose errors stand.
 */
void Context::names_refused(SyntaxElement e, Lost lost)
{
    if (!e || e.is_token())
        return;
    /* (an ill-formed one that specializes or instantiates names what another
       declares) */
    if (lost.why == Failure::Diagnosed &&
        (ExplicitInstantiation::accepts(e.kind()) ||
         ExplicitSpecialization::accepts(e.kind())))
        return;
    /* (one the parser did not finish: what may be a declarator's name) */
    if (e.is(SyntaxKind::Erroneous)) {
        syntax::DeclaredTokens names(e);
        while (SyntaxElement name = names.next())
            name_refused(name);
        return;
    }
    /* (an attribute's arguments declare nothing; a class's members and a
       namespace's are recorded in their own scopes, each a recovery
       point) */
    if (AttributeSpecifierSeq::accepts(e.kind()) ||
        FunctionBody::accepts(e.kind()) || Initializer::accepts(e.kind()) ||
        e.kind() == SyntaxKind::MemberSpecification ||
        e.kind() == SyntaxKind::DeclarationSeq)
        return;
    if (syntax::TemplateDeclaration::accepts(e.kind()))
        lost.of_template = true;
    if (SimpleDeclaration::accepts(e.kind()) ||
        MemberSimpleDeclaration::accepts(e.kind())) {
        /* (its declarators are its other children, one of any kind or a
           list; a structured binding's identifiers) */
        SyntaxElement specifiers;
        if (SimpleDeclaration::accepts(e.kind()))
            specifiers = SimpleDeclaration(e).decl_specifier_seq();
        for (SyntaxElement child : e.elements()) {
            /* (a type's name alone is a specifier that is used) */
            if (lost.redeclares && child.is_token() && child == specifiers)
                continue;
            if (!child.is_token() && DeclSpecifierSeq::accepts(child.kind())) {
                names_refused(child, lost);
            } else if (!child.is_token() &&
                       (InitDeclarators::accepts(child.kind()) ||
                        MemberDeclarators::accepts(child.kind()) ||
                        IdentifierList::accepts(child.kind()))) {
                for (SyntaxElement one : child.elements())
                    name_refused(one, lost);
            } else {
                name_refused(child, lost);
            }
        }
        return;
    }
    if (FunctionDefinition::accepts(e.kind())) {
        FunctionDefinition d(e);
        names_refused(d.decl_specifier_seq(), lost);
        name_refused(syntax::function_declarator(d), lost);
        return;
    }
    /* (an ill-formed one of these is refused as any other) */
    Lost introduced{.redeclares = lost.redeclares};
    if (AliasDeclaration::accepts(e.kind())) {
        if (lost.why != Failure::Diagnosed)
            name_refused(AliasDeclaration(e).identifier(), introduced);
        return;
    }
    if (ClassSpecifier::accepts(e.kind())) {
        /* (beside a class-head-name, the identifier is the
           class-virt-specifier) */
        auto head = ClassSpecifier(e).class_head();
        if (!head.class_head_name())
            name_refused(head.identifier(), introduced);
        return;
    }
    if (ElaboratedClassSpecifier::accepts(e.kind())) {
        name_refused(ElaboratedClassSpecifier(e).identifier(), introduced);
        return;
    }
    if (EnumSpecifier::accepts(e.kind())) {
        EnumSpecifier written(e);
        if (EnumHead head = written.enum_head())
            name_refused(head.identifier(), introduced);
        else
            name_refused(written.identifier(), introduced);
        ScratchFrame<SyntaxElement> definitions(scratch);
        syntax::enumerator_definitions(written, &definitions);
        for (SyntaxElement definition : definitions) {
            /* (an enumerator-definition's identifier is among its
               children; its value is an initializer of it) */
            if (definition.is_token()) {
                name_refused(definition, introduced);
                continue;
            }
            name_refused(*definition.elements().begin(), introduced);
        }
        return;
    }
    if (OpaqueEnumDeclaration::accepts(e.kind())) {
        name_refused(OpaqueEnumDeclaration(e).identifier(), introduced);
        return;
    }
    if (ConceptDefinition::accepts(e.kind())) {
        name_refused(syntax::concept_name(ConceptDefinition(e)), introduced);
        return;
    }
    if (NamedNamespaceDefinition::accepts(e.kind())) {
        name_refused(NamedNamespaceDefinition(e).identifier(), introduced);
        return;
    }
    if (NamespaceAliasDefinition::accepts(e.kind())) {
        /* (the alias, before the namespace it names) */
        name_refused(e, introduced);
        return;
    }
    if (UsingDeclaration::accepts(e.kind())) {
        ScratchFrame<syntax::ListedUsing> declarators(scratch);
        syntax::using_declarators(SyntaxRef(e), &declarators);
        for (syntax::ListedUsing one : declarators) {
            /* (its unqualified-id, last) */
            SyntaxElement last;
            for (SyntaxElement child : one.written.elements())
                last = child;
            name_refused(last, introduced);
        }
        return;
    }
    for (SyntaxElement child : e.elements())
        names_refused(child, lost);
}

bool Context::is_ill_formed_template(Name name) const
{
    uint32_t count = 0;
    for (RefusedName r : refused_names)
        count += r.name == name && r.ill_formed_template;
    return count != 0;
}

void Context::names_lost_in(Scope members)
{
    /* (by index: appending may move them) */
    uint32_t count = refused_names.size();
    for (uint32_t i = 0; i < count; i++) {
        RefusedName r = refused_names[i];
        if (r.scope == members.index())
            refused_names.append(
                {.scope = current.index(), .name = r.name, .origin = r.origin});
    }
}

void Context::definition_refused(Class c)
{
    refused_names.append({.scope = c.scope().index(),
                          .name = c.name(),
                          .origin = last_refusal()});
}

bool Context::is_refused_parameter(Declaration named) const
{
    if (refused_parameters.empty() || !named.as_variable())
        return false;
    return std::ranges::find(refused_parameters, named.where()) !=
           refused_parameters.end();
}

bool Context::has_refused_default(Variable parameter) const
{
    if (refused_defaults.empty())
        return false;
    return std::ranges::find(refused_defaults, parameter.where()) !=
           refused_defaults.end();
}

Optional<uint32_t> Context::refused(Scope region, Name name) const
{
    for (RefusedName r : refused_names)
        if (r.name == name && r.scope == region.index())
            return r.origin;
    /* (an instantiation's members are made from those of the pattern it
       was instantiated from, the primary's or a partial
       specialization's) */
    auto owner = region.owner();
    if (!owner)
        return none_value;
    auto class_ = owner->as_class();
    if (!class_)
        return none_value;
    auto pattern = class_->instantiation_pattern();
    if (!pattern)
        return none_value;
    return refused(pattern->members(), name);
}

bool Context::destroyed_by_callee(Type type) const
{
    auto c = type.as_class();
    return c && c->has_nontrivial_destructor() &&
           (microsoft_layout() || !c->is_nontrivial_for_calls().value_or(true));
}

} // namespace cplusplus::sema

} // extern "C++"
