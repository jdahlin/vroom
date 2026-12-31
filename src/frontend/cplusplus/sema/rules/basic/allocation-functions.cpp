/*
 * allocation-functions.cpp: [basic.stc.dynamic] (the header's).
 */
module;

#include <utility>
#include <algorithm>
#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_basic;
import :rules_class;
import :rules_expression;
import :rules_template;

extern "C++" {

namespace cplusplus::sema
{

/* [replacement.functions]/2: the signatures <new> declares that a program
   may replace: std::size_t or void*, then, in this order and each optional,
   the size (of a deallocation function), std::align_val_t and
   const std::nothrow_t&; no deallocation function has both a size and
   the last ([new.delete.single], [new.delete.array]) */
static ReplaceableAllocation replaceable(Context &context, Name name,
                                         ParameterList parameters)
{
    if (parameters.empty() || parameters.variadic())
        return ReplaceableAllocation::None;
    AllocationTypes types = allocation_types(context);
    ReplaceableAllocation form = ReplaceableAllocation::Implicit;
    bool sized = !name.is_deallocation();
    bool aligned = false;
    uint32_t i = 0;
    for (Parameter parameter : parameters) {
        Type type = parameter.type.unqualified();
        if (i++ == 0)
            continue;
        if (form == ReplaceableAllocation::Nothrow)
            return ReplaceableAllocation::None;
        if (!sized && !aligned && type == types.size)
            sized = true;
        else if (!aligned && types.align && type == *types.align)
            aligned = true;
        else if (types.nothrow && type == *types.nothrow &&
                 !(name.is_deallocation() && sized))
            form = ReplaceableAllocation::Nothrow;
        else
            return ReplaceableAllocation::None;
    }
    return form;
}

void AllocationRules::recognize(Function declared)
{
    if (declared.name().is_allocation() && declared.scope().is_global())
        declared.mark_replaceable(context, replaceable(context, declared.name(),
                                                       declared.parameters()));
}

Checked AllocationRules::declaration(SyntaxElement id, Name name, Type returns,
                                     ParameterList parameters, bool static_,
                                     SyntaxElement inline_)
{
    Scope scope = context.scope().outside_template_parameters();
    auto owner = scope.owner();
    auto of = Optional<Class>();
    if (owner)
        of = owner->as_class();
    /* [basic.stc.dynamic.allocation]/1: "a program is ill-formed if an
       allocation function is declared in a namespace scope other than
       global scope or declared static in global scope"; the messages are
       clang's */
    if (!of && !scope.is_global())
        return context.ill_formed(id, "basic.stc.dynamic.allocation",
                                  "'{}' cannot be declared inside a "
                                  "namespace",
                                  name);
    if (!of && static_)
        return context.ill_formed(id, "basic.stc.dynamic.allocation",
                                  "'{}' cannot be declared static in global "
                                  "scope",
                                  name);
    /* [replacement.functions]/3: "The program’s declarations shall not be
       specified as inline.  No diagnostic is required." (clang's one) */
    if (!of && inline_ &&
        replaceable(context, name, parameters) != ReplaceableAllocation::None)
        context.extension_warning(context.location(inline_),
                                  "inline-new-delete",
                                  "replacement function '{}' cannot be "
                                  "declared 'inline'",
                                  name);
    if (!of && replaceable(context, name, parameters) ==
                   ReplaceableAllocation::Implicit)
        if (Checked checked = implicit_exception(id, name, parameters);
            !checked)
            return checked.failure();
    Type void_ = Type::fundamental(FundamentalType::Void);
    Type returned = context.pointer_to(void_);
    if (name.is_deallocation())
        returned = void_;
    if (!returns.is_dependent() && !(returns.unqualified() == returned))
        return context.ill_formed(id, "basic.stc.dynamic.allocation",
                                  "'{}' must return type '{}'", name, returned);
    if (parameters.empty())
        return context.ill_formed(id, "basic.stc.dynamic.allocation",
                                  "'{}' must have at least one parameter",
                                  name);
    Parameter first = *parameters.begin();
    Type given = first.type.unqualified();
    if (!name.is_deallocation()) {
        /* "The first parameter shall have type std::size_t.  The first
           parameter shall not have an associated default argument" */
        Type size = Type::fundamental(context.size_type());
        if (given.is_dependent() && !(given == size))
            return dependent_first_parameter(id, name, false, size);
        if (!(given == size))
            return context.ill_formed(id, "basic.stc.dynamic.allocation",
                                      "'{}' takes type size_t ('{}') as first "
                                      "parameter",
                                      name, size);
        if (first.default_argument)
            return context.ill_formed(id, "basic.stc.dynamic.allocation",
                                      "parameter of '{}' cannot have a default "
                                      "argument",
                                      name);
        return done;
    }
    /* [basic.stc.dynamic.deallocation]/2: "A destroying operator delete
       shall be a class member function named operator delete.", /1: "shall
       have ... type void*" or, of a destroying one of a class C, C* */
    Type wanted = context.pointer_to(void_);
    AllocationTypes types = allocation_types(context);
    bool destroying = false;
    bool usual = true;
    uint32_t i = 0;
    for (Parameter parameter : parameters) {
        Type type = parameter.type.unqualified();
        if (i == 1)
            destroying = types.destroying && type == *types.destroying;
        /* /3: "additional optional parameters": a size, then an alignment */
        bool size = i == 2 && type == types.size;
        bool alignment = types.align && type == *types.align &&
                         (i == 2 || (i == 3 && parameters.size() == 4));
        usual = usual && (i < 2 || size || alignment);
        i++;
    }
    if (destroying && of && name.is_array_allocation())
        return context.ill_formed(id, "basic.stc.dynamic.deallocation",
                                  "destroying operator delete can only be a "
                                  "class member named operator delete");
    if (destroying && of)
        wanted = context.pointer_to(Type::of_class(*of));
    if (of && destroying && !usual)
        return context.ill_formed(id, "basic.stc.dynamic.deallocation",
                                  "destroying operator delete can have only an "
                                  "optional size and optional alignment "
                                  "parameter");
    if (given.is_dependent() && !(given == wanted))
        return dependent_first_parameter(id, name, destroying, wanted);
    if (!(given == wanted))
        return context.ill_formed(id, "basic.stc.dynamic.deallocation",
                                  "first parameter of '{}' must have type "
                                  "'{}'",
                                  name, wanted);
    return done;
}

/* [except.spec]/4, [basic.stc.dynamic]/2: the first declaration of a function
   every translation unit declares implicitly has the exception
   specification of that declaration (clang's words) */
Checked AllocationRules::implicit_exception(SyntaxElement id, Name name,
                                            ParameterList parameters)
{
    if (parameters.exception_state() != ExceptionState::Known)
        return done;
    /* (each declaration is compared with the one before) */
    bool written = true;
    Optional<Function> declared;
    for (Declaration d : context.declared_in(context.global_scope(), name))
        if (auto f = d.as_function(); f && f->parameters() == parameters) {
            written = f->parameters().declared().noexcept_written;
            declared = f;
        }
    if (name.is_deallocation() && parameters.non_throwing() &&
        written != parameters.declared().noexcept_written) {
        const char *before = "implicit";
        const char *now = "explicit";
        if (written)
            std::swap(before, now);
        context.warning(context.location(id),
                        "implicit-exception-spec-mismatch",
                        "function previously declared with an {} exception "
                        "specification redeclared with an {} exception "
                        "specification",
                        before, now);
        /* (one with a noexcept-specifier may be the implicit one) */
        if (declared && !written)
            context.note(declared->where(), "previous declaration is here");
    }
    if (declared || parameters.non_throwing() == name.is_deallocation())
        return done;
    return context.ill_formed(id, "except.spec",
                              "exception specification in declaration does "
                              "not match previous declaration");
}

/* [basic.stc.dynamic.allocation]/1, [basic.stc.dynamic.deallocation]/2: the
   first parameter's type is the one required in the template already
   (clang's words) */
Failed AllocationRules::dependent_first_parameter(SyntaxElement id, Name name,
                                                  bool destroying, Type wanted)
{
    if (destroying)
        return context.ill_formed(id, "basic.stc.dynamic.deallocation",
                                  "destroying '{}' cannot take a dependent "
                                  "type as its 1st parameter; use '{}' instead",
                                  name, wanted);
    return context.ill_formed(id, "basic.stc.dynamic.deallocation",
                              "'{}' cannot take a dependent type as its 1st "
                              "parameter; use '{}' instead",
                              name, wanted);
}

/* one implicit declaration, unless the program declared the function */
void AllocationRules::implicit_declaration(Location at, Name name,
                                           CheckedSpan<const Type> parameters)
{
    FunctionParameters list = context.parameters_start();
    for (Type type : parameters)
        context.add_parameter(list,
                              {.type = type, .where = at, .name = none_value});
    /* [basic.stc.dynamic]/2: the deallocation functions noexcept */
    list.non_throwing = name.is_deallocation();
    list.noexcept_written = name.is_deallocation();
    ParameterList given = context.parameter_list(list);
    for (Declaration d : context.declared_in(context.global_scope(), name))
        if (auto f = d.as_function(); f && f->parameters() == given) {
            context.drop_parameters(list);
            return;
        }
    Type returns = Type::fundamental(FundamentalType::Void);
    if (!name.is_deallocation())
        returns = context.pointer_to(returns);
    recognize(context.declare_function(at, name, returns, list, false,
                                       ConstexprKind::None, false));
}

void AllocationRules::implicit_declarations(Location at)
{
    if (context.allocation_declared == Context::AllocationDeclared::Aligned)
        return;
    AllocationTypes types = allocation_types(context);
    bool plain =
        context.allocation_declared == Context::AllocationDeclared::None;
    if (!plain && !types.align)
        return;
    EnteredScope global(context, context.global_scope());
    LinkageSpecified language(context, false, false);
    Type pointer = context.pointer_to(Type::fundamental(FundamentalType::Void));
    for (bool array : {false, true}) {
        Name new_ = Name::allocation(false, array);
        Name delete_ = Name::allocation(true, array);
        std::array<Type, 3> list{types.size, types.size, types.size};
        if (plain) {
            implicit_declaration(at, new_, {list.data(), 1});
            list[0] = pointer;
            implicit_declaration(at, delete_, {list.data(), 1});
            if (context.sized_deallocation())
                implicit_declaration(at, delete_, {list.data(), 2});
        }
        if (types.align) {
            list = {types.size, *types.align, *types.align};
            implicit_declaration(at, new_, {list.data(), 2});
            list[0] = pointer;
            implicit_declaration(at, delete_, {list.data(), 2});
            list[1] = types.size;
            if (context.sized_deallocation())
                implicit_declaration(at, delete_, {list.data(), 3});
        }
    }
    context.allocation_declared = Context::AllocationDeclared::Plain;
    if (types.align)
        context.allocation_declared = Context::AllocationDeclared::Aligned;
}

/* [support.dynamic]: enum class align_val_t : size_t {}; */
void AllocationRules::declare_alignment(Location at)
{
    if (!allocation_types(context).align) {
        EnteredScope std_(context, context.std_namespace(at).members());
        LinkageSpecified language(context, false, false);
        context.declare_enumeration(at, context.name_of("align_val_t"), true,
                                    context.size_type(), context.size_type());
    }
    implicit_declarations(at);
}

Analysed<AllocationRules::Found> AllocationRules::lookup(Name name,
                                                         Optional<Class> c,
                                                         Location at,
                                                         bool is_usual)
{
    if (c) {
        /* [class.free]/2, [expr.new]/12: "If this lookup fails to find the
           name ... the allocation function's name is looked up in the
           global scope" */
        auto found = MemberLookupRules(context).lookup(*c, name, at);
        if (!found)
            return found.failure();
        if (!found->found.empty())
            return Found{.functions = found->found, .in_class = true};
    }
    implicit_declarations(at);
    Context::Searching searching;
    if (context.watch() && is_usual)
        searching = context.searching_with({.is_usual = true});
    Restore<Context::Searching> searched(context.searching, searching);
    return Found{.functions = context.lookup_in(context.global_scope(), name),
                 .in_class = false};
}

Analysed<Function> AllocationRules::selected(Deallocated of, Location at)
{
    Name name = Name::allocation(true, of.array);
    auto found = lookup(name, of.of, at, true);
    if (!found)
        return found.failure();
    AllocationTypes types = allocation_types(context);
    auto chosen = usual_deallocation(
        found->functions, types,
        {.sized = of.sized && !found->in_class && context.sized_deallocation(),
         .aligned = of.aligned,
         .destroying = of.destroying && found->in_class});
    if (!chosen) {
        /* (at namespace scope the implicit ones are always found) */
        if (!of.of)
            return context.not_yet(at, "expr.delete",
                                   "a program without a usual deallocation "
                                   "function");
        Declaration owner = *of.of;
        return context.ill_formed(
            at, "expr.delete", "no suitable member '{}' in '{}'", name, owner);
    }
    /* [dcl.fct.def.delete]/2 */
    if (chosen->is_deleted()) {
        Failed failed = context.ill_formed(at, "dcl.fct.def.delete",
                                           "attempt to use a deleted function");
        context.note(chosen->where(),
                     "'{}' has been explicitly marked deleted here",
                     Declaration(*chosen));
        return failed;
    }
    /* (named in the class looked in: a using-declaration's access) */
    if (found->in_class)
        if (Checked checked =
                AccessRules(context).accessible(at, *chosen, *of.of);
            !checked)
            return checked.failure();
    return *chosen;
}

Analysed<Function> AllocationRules::usual(Deallocated of, Location at)
{
    auto chosen = selected(of, at);
    if (!chosen)
        return chosen;
    /* [temp.inst]/4 */
    if (Checked defined = TemplateRules(context).define(*chosen); !defined)
        return defined.failure();
    return chosen;
}

/* [class.dtor]/16: "the non-array deallocation function is determined as if
   for the expression delete this appearing in a non-virtual destructor of
   the destructor’s class" */
Analysed<DestructorDeallocation> AllocationRules::for_destructor(Class c,
                                                                 Location at)
{
    bool aligned = new_extended(Type::of_class(c));
    EnteredScope member(context, c.members());
    auto chosen = selected(
        {.of = c, .aligned = aligned, .sized = true, .destroying = true}, at);
    if (!chosen)
        return chosen.failure();
    AllocationTypes types = allocation_types(context);
    if (aligned && !types.align && chosen->scope().is_global())
        return DestructorDeallocation{
            .function = none_value,
            .parameters = {.sized = true, .aligned = true}};
    return DestructorDeallocation{
        .function = *chosen, .parameters = *usual_parameters(*chosen, types)};
}

/* (used only where a `delete[]` of the class is: its errors are that
   expression's) */
void AllocationRules::array_for_destructor(Class c, Location at)
{
    HackShare hack_share(27);
    if (!context.microsoft_layout())
        return;
    Diagnostics::Trap trap(context);
    bool aligned = new_extended(Type::of_class(c));
    auto found = lookup(Name::allocation(true, true), c, at);
    trap.answered();
    if (!found)
        return;
    AllocationTypes types = allocation_types(context);
    auto chosen = usual_deallocation(
        found->functions, types,
        {.sized = !found->in_class && context.sized_deallocation(),
         .aligned = aligned});
    if (!chosen || chosen->is_deleted())
        return;
    if (aligned && !types.align && !found->in_class)
        context.set_array_deallocation(
            c, {.function = none_value,
                .parameters = {.sized = true, .aligned = true}});
    else if (TemplateRules(context).define(*chosen))
        context.set_array_deallocation(
            c, {.function = *chosen,
                .parameters = *usual_parameters(*chosen, types)});
}

Checked AllocationRules::destructor_deallocation(Class c, Location at)
{
    HackShare hack_share(28);
    if (!virtual_destructor(c) || Type::of_class(c).is_dependent())
        return done;
    auto chosen = for_destructor(c, at);
    if (!chosen)
        return chosen.failure();
    /* [expr.delete]/10: a destroying one is given `this`, converted to its
       parameter's type in the destructor's context */
    if (chosen->function && chosen->parameters.destroying) {
        Parameter object = *chosen->function->parameters().begin();
        auto base = object.type.as_pointer()->pointee().as_class();
        if (base && !(*base == c)) {
            EnteredScope member(context, c.members());
            if (Checked checked = AccessRules(context).base_accessible(
                    object.where, c, *base);
                !checked) {
                context.note(at, "while checking implicit 'delete this' for "
                                 "virtual destructor");
                return checked;
            }
        }
    }
    context.set_deallocation(c, *chosen);
    array_for_destructor(c, at);
    /* [temp.inst]/4 */
    if (chosen->function)
        return TemplateRules(context).define(*chosen->function);
    return done;
}

void AllocationRules::defaulted_destructor_deallocation(Class c)
{
    HackShare hack_share(29);
    if (!virtual_destructor(c) || Type::of_class(c).is_dependent())
        return;
    Diagnostics::Trap trap(context);
    uint32_t refused = context.refusals();
    auto chosen = for_destructor(c, Declaration(c).where());
    bool failed = trap.sprung() && context.refusals() == refused;
    trap.answered();
    if (chosen) {
        context.set_deallocation(c, *chosen);
        array_for_destructor(c, Declaration(c).where());
    } else if (failed) {
        context.mark_deallocation_missing(c);
    }
}

void AllocationRules::declared_destructor_deallocation(Class c)
{
    HackShare hack_share(30);
    if (!virtual_destructor(c) || Type::of_class(c).is_dependent())
        return;
    Diagnostics::Trap trap(context);
    auto chosen = for_destructor(c, Declaration(c).where());
    bool defined = static_cast<bool>(chosen);
    if (chosen && chosen->function)
        defined =
            static_cast<bool>(TemplateRules(context).define(*chosen->function));
    trap.answered();
    if (defined)
        context.set_deallocation(c, *chosen);
    array_for_destructor(c, Declaration(c).where());
}

void AllocationRules::completed_class_deallocation(Class c)
{
    /* (a deleted one is provided too: never called) */
    if (auto declared = c.provided_destructor()) {
        /* [impl.clang]: by Microsoft's ABI each unit with the virtual table
           makes the one it holds, wherever the destructor is defined */
        if (context.microsoft_layout() && !declared->is_deleted())
            declared_destructor_deallocation(c);
        return;
    }
    defaulted_destructor_deallocation(c);
    /* [class.virtual]/17: a deleted destructor overrides a base's virtual
       one, implicitly declared or not */
    if (!c.has_restricted_destructor() || Type::of_class(c).is_dependent() ||
        !destruction(c).subobject_deleted)
        return;
    for (BaseClass base : c.bases()) {
        auto overridden = virtual_destructor(base.base);
        if (!overridden || destruction(base.base).subobject_deleted)
            continue;
        Location at = Declaration(c).where();
        if (auto declared = c.destructor())
            at = declared->where();
        (void)context.ill_formed(at, "class.virtual",
                                 "deleted function '~{}' cannot override a "
                                 "non-deleted function",
                                 Declaration(c).name());
        context.note(overridden->where(),
                     "overridden virtual function is here");
        SpecialMemberRules(context).deleted_destructor_because(c);
        return;
    }
}

bool AllocationRules::array_cookie(Type element)
{
    element = element.element_type();
    auto c = element.as_class();
    if (!c)
        return false;
    if (c->has_nontrivial_destructor())
        return true;
    if (context.microsoft_layout())
        return false;
    AllocationTypes types = allocation_types(context);
    auto usual = usual_deallocation(
        class_deallocation_functions(context, *c, Name::allocation(true, true)),
        types, {});
    return usual && usual_parameters(*usual, types)->sized;
}

bool AllocationRules::new_extended(Type type) const
{
    auto layout = context.layout(type);
    return context.aligned_new() && layout && layout->alignment > 16;
}

} // namespace cplusplus::sema

} // extern "C++"
