/*
 * argument-dependent-lookup.cpp: [basic.lookup.argdep], see
 * argument-dependent-lookup.h.  Moved from the call's analysis
 * (expression/function-call.cpp), which had it from sema/'s.
 */
module;

#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_basic;
import :rules_expression;
import :rules_template;

extern "C++" {

namespace cplusplus::sema
{

/* [basic.lookup.argdep]/3: "Let X be the lookup set produced by
   unqualified lookup ([basic.lookup.unqual]) and let Y be the lookup set
   produced by argument dependent lookup (defined as follows).  If X
   contains ... a block-scope function declaration that is not a
   using-declaration ... then Y is empty.  Otherwise Y is the set of
   declarations found in the namespaces associated with the argument types
   as described below.  The set of declarations found by the lookup of the
   name is the union of X and Y."  (X holds no class member and only
   functions here: the call's analysis saw to it; an operator's lookup
   passes members by, [over.match.oper]/3.2.) */
ArgumentDependentLookup::ArgumentDependentLookup(
    Context &context, Name name, LookupResult unqualified,
    const ScratchFrame<Expression> &arguments, bool performed)
    : context(context), name(name), unqualified(unqualified),
      namespaces(context.scratch), at(LookupResult().end())
{
    if (!performed)
        return;
    for (auto entry = unqualified.begin(); entry != unqualified.end(); ++entry)
        if (entry.entry().is_block_declaration())
            return;
    /* /2: "if the argument is the name or address of a set of overloaded
       functions and/or function templates, its associated entities and
       namespaces are the union of those associated with each of the
       members of the set" */
    for (Expression argument : arguments) {
        if (argument.kind() == ExpressionKind::OverloadSet) {
            for (uint32_t i = 0; i < argument.overload_count(); i++)
                associate_member(argument.overload(i));
            continue;
        }
        auto chosen = specialization_named(argument);
        if (!chosen) {
            associate(argument.type());
            continue;
        }
        Template of = chosen->of();
        for (Declaration member : context.lookup_in(of.scope(), of.name()))
            if (member.as_template())
                associate_member(member);
    }
    /* [ext:vcc_iterator_lookup]: programs write sort(v.begin(), v.end()),
       which finds std::sort where a vector's iterator is a class of std.
       Ours is a pointer.  (Added here: the scratch frames are a stack) */
    if (!unqualified.empty() || context.errors_trapped())
        return;
    bool is_of_pointers = false;
    for (Expression argument : arguments)
        is_of_pointers = is_of_pointers || argument.type().as_pointer();
    if (!is_of_pointers)
        return;
    last_resort = namespaces.size();
    if (auto library = library_of_ours(context))
        NameLookup::associated_namespace(*library, namespaces);
}

Optional<Scope> ArgumentDependentLookup::library_of_ours(Context &context)
{
    for (Declaration outer :
         context.lookup_in(context.global_scope(), context.name_of("std"))) {
        auto std_ = outer.as_namespace();
        if (!std_)
            continue;
        for (Declaration inner :
             context.lookup_in(std_->members(), context.name_of("__v1")))
            if (auto ours = inner.as_namespace(); ours && ours->is_inline())
                return std_->members();
    }
    return none_value;
}

/* the function template specialization that a template-id names, alone of
   its set ([temp.arg.explicit]/4): the set is still what the argument names
   (CWG33), the templates of its name, one that does not take the arguments
   among them */
Optional<Specialization>
ArgumentDependentLookup::specialization_named(Expression argument)
{
    if (argument.kind() == ExpressionKind::AddressOf)
        argument = argument.operand();
    if (argument.kind() != ExpressionKind::Name)
        return none_value;
    auto function = argument.named().as_function();
    if (!function)
        return none_value;
    return function->specialization();
}

/* a member of a set of functions: "the entities and namespaces associated
   with its parameter types and return type" */
void ArgumentDependentLookup::associate_member(Declaration member)
{
    auto function = member.as_function();
    if (auto t = member.as_template())
        if (auto pattern = t->pattern())
            function = pattern->as_function();
    if (!function)
        return;
    /* (not its exception specification, which is not needed) */
    for (Parameter parameter : function->parameters())
        associate(parameter.type);
    associate(function->return_type());
}

/* [basic.lookup.argdep]/2: whether the entities associated with `type` are
   those of `region` at most, a class of it without friends or base classes
   among them: the lookup by arguments finds there what unqualified lookup
   found */
bool ArgumentDependentLookup::associates_only(Type type, Scope region)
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
    /* /4: an inline namespace set is searched whole, unqualified lookup stops
       at the first namespace of it with the name */
    if (region.has_inline_namespaces())
        return false;
    if (auto owner = region.owner())
        if (auto namespace_ = owner->as_namespace();
            namespace_ && namespace_->is_inline())
            return false;
    BaseList bases = c->bases();
    return bases.begin() == bases.end();
}

/* [basic.lookup.argdep]/2: "If T is a class type (including unions), its
   associated entities are: the class itself; the class of which it is a
   member, if any; and its direct and indirect base classes.  Its associated
   namespaces are the innermost enclosing namespaces of its associated
   entities."; "If T is an enumeration type, its
   associated namespace is the innermost enclosing namespace of its
   declaration"; "If T is a pointer to U or an array of U, its associated
   namespaces and entities are those associated with U."; "If T is a
   function type, its associated namespaces and entities are those
   associated with the function parameter types and those associated with
   the return type."; a fundamental type has none */
void ArgumentDependentLookup::associate(Type type)
{
    /* (an expression's type is no reference, [expr.type]/1, but a
       function type's parameter or return type may be: its entities are
       those of the type referred to) */
    if (auto reference = type.as_reference()) {
        associate(reference->referred());
        return;
    }
    if (auto pointer = type.as_pointer()) {
        associate(pointer->pointee());
        return;
    }
    if (auto array = type.as_array()) {
        associate(array->element());
        return;
    }
    /* "If T is a pointer to a member function of a class X, its associated
       namespaces and entities are those associated with the function
       parameter types and return type, together with those associated with
       X."; of a data member, "those associated with the member type together
       with those associated with X" */
    if (auto member = type.as_member_pointer()) {
        associate(member->member_type());
        associate(member->class_type());
        return;
    }
    if (auto function = type.as_function_type()) {
        if (!function_types.insert(*type.stored().compound_record()))
            return;
        for (Type parameter : function->parameter_types())
            associate(parameter);
        associate(function->return_type());
        return;
    }
    if (auto class_ = type.as_class()) {
        if (context.is_va_list_tag(*class_))
            return;
        associate_class(*class_);
        auto specialization = class_->specialization();
        if (!specialization)
            return;
        if (with_arguments.insert(class_->index()))
            associate_arguments(*specialization);
    }
    if (auto enumeration = type.as_enumeration())
        associate_namespace_of(*enumeration);
}

/* [basic.lookup.argdep]/4: "Any using-directives in N are ignored." and
   "All names except those of (possibly overloaded) functions and
   function templates are ignored." */
void ArgumentDependentLookup::associate_class(Class c, bool base)
{
    /* (one without a definition so far: next records what it may add) */
    const auto undefined = context.undefined_collected();
    if (!c.specialization())
        context.collect_undefined(none_value);
    /* [temp.inst]/2: its bases and friends are associated (a failure is
       reported there; the lookup goes on without them) */
    (void)TemplateRules(context).complete(c);
    /* (a class met as a base class before: the class it is a member of is
       associated now) */
    if (!with_bases.insert(c.index())) {
        context.collect_undefined(undefined);
        if (!base)
            associate_namespace_of(c);
        return;
    }
    namespaces.add(c.members());
    if (context.watch() && !base)
        direct.add(c.members());
    /* (a unit that does not define the class has it without bases: that
       tells only when something is found through one, see next) */
    context.aside(true);
    BaseList bases = c.bases();
    context.aside(false);
    context.collect_undefined(undefined);
    if (context.watch() && bases.begin() != bases.end())
        derived.append(c);
    for (BaseClass of : bases)
        associate_class(of.base, true);
    associate_namespace_of(c, base);
}

/* the innermost enclosing namespace of an associated entity; the class of
   which it is a member, if any, is associated too (its friends are
   visible, its bases are not associated) */
void ArgumentDependentLookup::associate_namespace_of(Declaration entity,
                                                     bool base)
{
    Scope region = entity.scope();
    if (auto owner = region.owner(); owner && !base)
        if (auto member_of = owner->as_class()) {
            namespaces.add(member_of->members());
            if (context.watch())
                direct.add(member_of->members());
        }
    while (region.kind() != ScopeKind::Namespace)
        region = *region.enclosing();
    if (context.several_module_units())
        associate_module(entity, region);
    NameLookup::associated_namespace(region, namespaces);
    if (context.watch() && !base)
        NameLookup::associated_namespace(region, direct);
}

/* the innermost namespace around `region` that is not inline */
static Scope not_inline(Scope region)
{
    for (auto owner = region.owner(); owner; owner = region.owner()) {
        auto named = owner->as_namespace();
        if (!named || !named->is_inline())
            break;
        region = named->scope();
    }
    return region;
}

void ArgumentDependentLookup::associate_module(Declaration entity, Scope region)
{
    Declaration outermost = entity;
    while (outermost.scope().kind() != ScopeKind::Namespace &&
           outermost.scope().owner())
        outermost = *outermost.scope().owner();
    if (auto c = outermost.as_class())
        if (auto made = c->specialization())
            outermost = made->of();
    if (!outermost.is_attached_to_module())
        return;
    const ModuleUnits &units = context.module_units();
    if (auto module = units.module_of(units.unit_of(outermost.index())))
        attached.append({.module = *module, .region = not_inline(region)});
}

/* /4.4: "Any exported declaration D in N declared within the purview of a
   named module M ([module.interface]) is visible if there is an associated
   entity attached to M with the same innermost enclosing non-inline namespace
   as D."; /4.5: "If the lookup is for a dependent name ..., any declaration D
   in N is visible if D would be visible to qualified name lookup
   ([namespace.qual]) at any point in the instantiation context
   ([module.context]) of the lookup" */
bool ArgumentDependentLookup::is_visible(Declaration d) const
{
    if (context.sees_from_context(d))
        return true;
    if (!d.is_exported())
        return false;
    const ModuleUnits &units = context.module_units();
    auto module = units.module_of(units.unit_of(d.index()));
    Scope region = not_inline(d.scope());
    for (const AttachedEntity &entity : attached)
        if (module && entity.module == *module && entity.region == region)
            return true;
    return false;
}

/* [basic.lookup.argdep]/2: a class template specialization's associated
   namespaces and entities also include "the namespaces and entities
   associated with the types of the template arguments provided for
   template type parameters (excluding template template parameters)",
   "the namespaces of which any template template arguments are members;
   and the classes of which any member templates used as template
   template arguments are members"; of T itself, not of a base class or of
   the class it is a member of (CWG384) */
void ArgumentDependentLookup::associate_arguments(Specialization list)
{
    for (uint32_t i = 0; i < list.argument_count(); i++) {
        TemplateArgument argument = list.argument(i);
        if (argument.kind == TemplateArgumentKind::Type) {
            associate(context.bound_type(argument.type));
        } else if (argument.kind == TemplateArgumentKind::Pack) {
            associate_arguments(context.elements(argument));
        } else if (argument.kind == TemplateArgumentKind::Template) {
            Scope region = context.named_template(argument).scope();
            if (region.kind() == ScopeKind::Class) {
                if (auto of = region.owner()->as_class())
                    associate_class(*of);
                continue;
            }
            while (region.kind() != ScopeKind::Namespace)
                region = *region.enclosing();
            NameLookup::associated_namespace(region, namespaces);
            if (context.watch())
                NameLookup::associated_namespace(region, direct);
        }
    }
}

bool ArgumentDependentLookup::met_before(Declaration d)
{
    if (!met.insert(d.index()))
        return true;
    /* [dcl.link]/6: a function with C language linkage declared in two
       namespaces is one */
    if (!d.has_c_language_linkage())
        return false;
    for (const Declaration &earlier : c_language)
        if (NameLookup::same_entity(earlier, d))
            return true;
    c_language.append(d);
    return false;
}

bool ArgumentDependentLookup::found_before(Declaration d)
{
    /* (X, once there is something to compare with it) */
    if (!compared) {
        compared = true;
        for (Declaration earlier : unqualified)
            (void)met_before(earlier);
    }
    return met_before(d);
}

void ArgumentDependentLookup::for_operands(
    const ScratchFrame<Expression> &operands)
{
    if (!context.early_definitions && !context.watch())
        return;
    operand_count = operands.size();
    /* (what is asked of them decides no answer: an unknown one may match) */
    context.aside(true);
    operand_types = told_operands(context, operands.span());
    context.aside(false);
    if (context.watch())
        with =
            context.searched_with(searched_operands(context, operands.span()));
}

void ArgumentDependentLookup::for_call(
    const ScratchFrame<Expression> &arguments)
{
    if (context.watch())
        with =
            context.searched_with(searched_by_call(context, arguments.span()));
}

Context::SearchedWith ArgumentDependentLookup::searched_by_call(
    Context &context, CheckedSpan<const Expression> operands)
{
    Context::SearchedWith searched = searched_operands(context, operands);
    searched.is_call = true;
    for (Expression operand : operands)
        searched.waits = searched.waits || operand.is_type_dependent();
    return searched;
}

Analysed<LookupResult> ArgumentDependentLookup::found_for(
    Context &context, NameLookup &lookup, Optional<Scope> qualified, Name name,
    Location at, Context::SearchedWith operands, uint32_t from)
{
    Restore<Context::Searching> searched(
        context.searching, context.searching_with(operands, from));
    auto found = found_in(lookup, qualified, name, at);
    if (!found || found->empty() || operands.waits)
        return found;
    bool may = false;
    context.aside(true);
    for (Declaration d : *found)
        may = may || context.may_match(d, operands);
    context.aside(false);
    if (!may)
        return found;
    operands.ends = found->begin().entry().scope().index();
    context.searching = context.searching_with(operands, from);
    return found_in(lookup, qualified, name, at);
}

Analysed<LookupResult>
ArgumentDependentLookup::found_in(NameLookup &lookup, Optional<Scope> qualified,
                                  Name name, Location at)
{
    if (qualified)
        return lookup.in_namespace(*qualified, name, at);
    return lookup.unqualified(name, at);
}

Context::SearchedWith ArgumentDependentLookup::searched_operands(
    Context &context, CheckedSpan<const Expression> operands)
{
    Context::SearchedWith searched = {.count = operands.size()};
    /* (what is asked to tell it is no question of the unit's) */
    context.aside(true);
    const auto told = told_operands(context, operands);
    context.aside(false);
    uint32_t i = 0;
    for (Expression operand : operands) {
        if (i == told.size())
            break;
        /* (a value of no class type too: what one converts to is not told
           apart, Context::may_match) */
        const Type type = operand.type();
        if (told[i])
            searched.operands[i] = told[i]->stored();
        else if (operand.kind() != ExpressionKind::OverloadSet &&
                 operand.kind() != ExpressionKind::BracedList &&
                 (type.is_arithmetic() || type.as_pointer()))
            searched.operands[i] = type.stored();
        i++;
    }
    return searched;
}

std::array<Optional<Type>, 2>
ArgumentDependentLookup::told_operands(Context &context,
                                       CheckedSpan<const Expression> operands)
{
    std::array<Optional<Type>, 2> told = {};
    uint32_t i = 0;
    for (Expression operand : operands) {
        if (i == told.size())
            break;
        Type type = operand.type();
        /* (0 is a null pointer constant too, [conv.ptr]/1; a string literal
           converts as no other array, a set of functions as none) */
        bool is_told = operand.kind() != ExpressionKind::OverloadSet &&
                       operand.kind() != ExpressionKind::BracedList;
        if (auto c = type.as_class())
            is_told = is_told && Declaration(*c).is_defined();
        else if (!type.as_enumeration())
            is_told = is_told && operand.is_lvalue() && !type.as_array() &&
                      !type.as_function_type();
        if (is_told && operand.is_lvalue())
            type = context.reference_to(type, true);
        if (is_told)
            told[i] = type;
        i++;
    }
    return told;
}

/* `c` is a specialization of `of`, or derived from one
   ([temp.deduct.call]/4.3) */
static bool is_made_of(Class c, Template of)
{
    auto made = c.specialization();
    bool is_one = made && made->of() == of;
    for (BaseClass base : c.bases())
        is_one = is_one || is_made_of(base.base, of);
    return is_one;
}

/* whether an operand of type `from` may be an argument for a parameter of
   type `to` */
static bool may_reach(Context &context, Optional<Type> from, Type to,
                      Location at)
{
    if (!from)
        return true;
    if (!to.is_dependent())
        return ExpressionRules(context).may_convert(at, *from, to);
    if (auto reference = to.as_reference())
        to = reference->referred();
    if (to.as_array())
        return true;
    auto written = to.unqualified().as_dependent_specialization();
    if (!written)
        return true;
    /* (deduced from the operand's own type, not from what it converts to) */
    Template of = context.specialization(*written).of();
    if (of.parameter_position() || !of.pattern() || !of.pattern()->as_class())
        return true;
    auto c = from->without_reference().as_class();
    return c && is_made_of(*c, of);
}

/* `d` may be a viable function ([over.match.viable]) for the operands, in
   their order or as a rewritten candidate in the other
   ([over.match.oper]/3.4.4) */
static bool may_be_viable(Context &context, Declaration d,
                          const Context::EarlyLookup &searched)
{
    auto f = d.as_function();
    if (auto t = d.as_template(); t && t->pattern())
        f = t->pattern()->as_function();
    if (!f)
        return true;
    ScratchFrame<Type> parameters(context.scratch);
    for (Parameter parameter : f->parameters())
        parameters.append(parameter.type);
    const uint32_t count = parameters.size();
    if (!searched.operand_count || count != searched.operand_count)
        return true;
    const Location at = d.where();
    bool in_order = true;
    bool reversed = count == 2;
    for (uint32_t i = 0; i < count; i++) {
        in_order = in_order &&
                   may_reach(context, searched.operands[i], parameters[i], at);
        reversed = reversed && may_reach(context, searched.operands[1 - i],
                                         parameters[i], at);
    }
    return in_order || reversed;
}

/* `d` would be in the answer: the watched unit may not have it, nor what
   looked it up, and a call may have no use for it (none: true, it is stale) */
static bool found_since(Context &context, uint32_t number, Declaration d)
{
    if (!context.watch())
        return true;
    if (uint32_t with = context.early_lookups[number].with) {
        const Context::SearchedWith &given = context.searches_with[with - 1];
        /* (one that waits is looked up again when its operands are known) */
        context.aside(true);
        const bool may = given.waits || context.may_match(d, given);
        context.aside(false);
        if (!may)
            return false;
    }
    (*context.watch()).finds_since(number, d.watched());
    return false;
}

/* the class of `searched`, which had no definition then, has one now that
   gives the lookup something: a friend of its own or of a base class, or a
   function of a base class's namespace */
static bool gives_since(Context &context, Class c, Scope around,
                        const Context::EarlyLookup &searched, uint32_t number)
{
    if (!c.is_defined())
        return false;
    auto friends = c.first_friend();
    while (auto hidden = context.next_hidden_friend(searched.name, friends))
        if (may_be_viable(context, *hidden, searched) &&
            found_since(context, number, *hidden))
            return true;
    Scope region = Declaration(c).scope();
    while (region.kind() != ScopeKind::Namespace)
        region = *region.enclosing();
    if (region.index() != around.index())
        for (Declaration d : context.declared_in(region, searched.name))
            if (may_be_viable(context, d, searched) &&
                found_since(context, number, d))
                return true;
    for (BaseClass of : c.bases())
        if (gives_since(context, of.base, around, searched, number))
            return true;
    return false;
}

bool ArgumentDependentLookup::early_ones_stale(Context &context)
{
    if (!context.early_end)
        return false;
    uint32_t number = 0;
    for (const Context::EarlyLookup &searched : context.early_lookups) {
        bool is_stale = false;
        Scope region = context.scope_at(searched.region);
        if (region.kind() == ScopeKind::Class) {
            Scope around = region;
            while (around.kind() != ScopeKind::Namespace)
                around = *around.enclosing();
            is_stale = gives_since(context, *region.owner()->as_class(), around,
                                   searched, number);
            region = around;
        }
        for (Declaration d : context.declared_in(region, searched.name))
            is_stale = is_stale || (!d.index().precedes(*context.early_end) &&
                                    may_be_viable(context, d, searched) &&
                                    found_since(context, number, d));
        if (is_stale)
            return true;
        number++;
    }
    return false;
}

void ArgumentDependentLookup::record_undefined(Scope of_class)
{
    if (!context.early_definitions)
        return;
    const auto undefined = context.undefined_collected();
    context.collect_undefined(none_value);
    context.aside(true);
    const bool is_defined = of_class.owner()->is_defined();
    context.aside(false);
    context.collect_undefined(undefined);
    if (is_defined)
        return;
    context.early_lookups.append({.region = of_class.index(),
                                  .name = name,
                                  .operand_count = operand_count,
                                  .operands = operand_types,
                                  .with = with});
    if (context.watch())
        (*context.watch()).looks_up(context.early_lookups.size() - 1);
}

/* the next declaration is found in `region`: perhaps only because these
   classes are defined */
void ArgumentDependentLookup::found_in(Scope region)
{
    if (derived.empty() || !direct.add(region))
        return;
    for (Class c : derived)
        (void)c.bases();
}

Optional<Declaration> ArgumentDependentLookup::next()
{
    const Name equal = Name::operator_of(PreprocessingOpOrPunc::EqualEqual);
    Restore<Context::Searching> searched_so(
        context.searching,
        {.with = with, .depth = context.instantiation_depth});
    for (;;) {
        /* [basic.lookup.argdep]/4.3: "Any namespace-scope friend functions
           or friend function templates ([class.friend]) declared in classes with reachable
           definitions in the set of associated entities are visible within
           their respective namespaces even if they are not visible during
           an ordinary lookup" */
        if (befriending) {
            if (auto hidden = context.next_hidden_friend(name, friend_at)) {
                if (found_before(Declaration(*hidden)))
                    continue;
                found_in(befriending->members());
                found_one = true;
                return Declaration(*hidden);
            }
            befriending = none_value;
        }
        while (at == LookupResult().end()) {
            if (searched == namespaces.size() ||
                (searched == last_resort && found_one))
                return none_value;
            Scope region = namespaces[searched++];
            if (region.kind() == ScopeKind::Class) {
                record_undefined(region);
                befriending = region.owner()->as_class();
                friend_at = befriending->first_friend();
                break;
            }
            /* (a search of the same namespace for the same name again
               tells nothing new) */
            const Context::EarlyLookup searching = {.region = region.index(),
                                                    .name = name,
                                                    .operand_count =
                                                        operand_count,
                                                    .operands = operand_types,
                                                    .with = with};
            if (context.early_definitions &&
                (context.early_lookups.empty() ||
                 context.early_lookups.back() != searching))
                context.early_lookups.append(searching);
            if (context.early_definitions && context.watch())
                (*context.watch()).looks_up(context.early_lookups.size() - 1);
            /* (overloaded-operators.cpp, matched_by_not_equal) */
            Context::EarlyLookup unequal = searching;
            unequal.name =
                Name::operator_of(PreprocessingOpOrPunc::ExclamationEqual);
            if (context.early_definitions && name == equal) {
                context.early_lookups.append(unequal);
                if (context.watch())
                    (*context.watch())
                        .looks_up(context.early_lookups.size() - 1);
            }
            /* (what each unit has there: is_visible() says which are in Y) */
            ReachableNames every_unit(context);
            at = context.lookup_in(region, name).begin();
        }
        if (befriending)
            continue;
        Declaration d = *at;
        bool visible = !context.several_module_units() ||
                       is_visible(at.entry().introduction());
        {
            ReachableNames every_unit(context);
            ++at;
        }
        if (!visible)
            continue;
        /* (in a template's body that waited: as at its definition) */
        if (auto limit = context.namespace_limit(none_value);
            limit && !d.index().precedes(*limit))
            continue;
        if ((d.as_function() || d.as_template()) && !found_before(d)) {
            found_in(namespaces[searched - 1]);
            found_one = true;
            return d;
        }
    }
}

} // namespace cplusplus::sema

} // extern "C++"
