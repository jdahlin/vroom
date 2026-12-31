/*
 * instantiation.cpp: [temp.inst] the definitions of specializations,
 * instantiated from their patterns.
 *
 * Order: a function template
 * specialization's declaration is made where deduction names it, its
 * definition where overload resolution chooses it ([temp.inst]/4:
 * "implicitly instantiated when the specialization is referenced in a
 * context that requires a function definition to exist"), once.  A class
 * template specialization is instantiated where it is named (clang waits
 * until it must be complete, [temp.inst]/2), its members declared then
 * ([temp.inst]/3), a member function's body when it is chosen; its
 * destructor's at once (lowering calls it where nothing chooses it).  An
 * instantiation is analysed in the template's own scope, not the
 * user's.
 */
module;

#include <atomic>
#include <ranges>
#include "port/task.h"
#include <time.h>
#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

module cplusplus;

import :internal;
import :rules_template;
import :rules_declaration;
import :rules_class;
import :rules_basic;
import :rules_expression;
import :context;
import :rules_initialization;
import :rules_statement;

extern "C++" {

#include <stdio.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
int hack_child;
namespace cplusplus::sema
{

Checked TemplateRules::exception_needed(Function used)
{
    auto at = used.declared_parameters().exception;
    if (!at ||
        used.parameters().exception_state() != ExceptionState::Uninstantiated)
        return done;
    HackShare hack_share(5);
    if (used.parameters().exception_state() != ExceptionState::Uninstantiated)
        return done;
    context.set_exception_specification(*at,
                                        {.state = ExceptionState::Finding});
    Checked made = instantiate_definition(used, Needed::ExceptionSpecification);
    if (!made)
        context.set_exception_specification(
            *at, {.state = failed_exception(made.failure())});
    return made;
}

Checked TemplateRules::instantiate_conditions(Function used)
{
    return instantiate_definition(used, Needed::Conditions);
}

/* [impl.clang]: the instance of a function of the template that is defaulted
   and cannot be, needed */
Checked TemplateRules::defaulted_validly(Function used)
{
    if (context.defaulted_in_error.empty())
        return done;
    Optional<Declaration> pattern = used.instantiated_from();
    if (auto made = used.specialization())
        pattern = made->of().pattern();
    for (DeclarationIndex i : context.defaulted_in_error)
        if (pattern && pattern->index() == i)
            return context.ill_formed(pattern->where(), "dcl.fct.def.default",
                                      "only special member functions and "
                                      "comparison operators may be defaulted");
    return done;
}

#ifdef HACK_TIMED
static void hack_text(const DiagnosticText &out) { fwrite(out.text(), 1, out.size(), stderr); fputc(10, stderr); }
static unsigned long long hack_inner_f;
struct HackTimedF {
    Context &c; Function p; unsigned long long t0 = __builtin_ia32_rdtsc(), outer = hack_inner_f; bool had;
    HackTimedF(Context &c, Function p) : c(c), p(p) { hack_inner_f = 0; had = static_cast<bool>(p.body()); }
    ~HackTimedF() { unsigned long long t = __builtin_ia32_rdtsc() - t0; if (!had) { hack_body_time[Declaration(p).index().hashed() & 0x3fffff] += (t - hack_inner_f) / 100; DiagnosticText out; if (auto m = p.member_of()) c.append_type(out, Type::of_class(*m)); out.append(" "); if (auto f = p.specialization()) c.format(out, "{}", TemplateBindings{*f}); size_t k = 1; const char *y = "?"; if (!(p.name() == Name{0})) y = c.spelling(p.name(), &k); fprintf(stderr, "IF %.*s %llu ", (int)k, y, t - hack_inner_f); hack_text(out); } hack_inner_f = outer + (__builtin_ia32_rdtsc() - t0); }
};
#endif
static double hack_ms()
{
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<double>(t.tv_sec) * 1e3 + static_cast<double>(t.tv_nsec) * 1e-6;
}
/* who defines a function, and the ones this thread is defining */
static std::atomic<uint32_t> hack_copies;
static constinit thread_local uint32_t hack_own[256];
static constinit thread_local uint32_t hack_own_count;
static bool hack_others(Function f)
{
    for (uint32_t i = 0; i < hack_own_count; i++)
        if (hack_own[i] == f.index().hashed())
            return false;
    return true;
}
struct HackDefining {
    explicit HackDefining(Function f)
    {
        if (hack_own_count == 256)
            hack_give_up("definitions nested too deep");
        hack_own[hack_own_count++] = f.index().hashed();
    }
    ~HackDefining() { hack_own_count--; }
    HackDefining(const HackDefining &) = delete;
    HackDefining &operator=(const HackDefining &) = delete;
};

Checked TemplateRules::define(Function used)
{
    /* (one that an evaluation or a declaration may ask for is made whole) */
    HackShare hack_share(13, used.has_undeduced_return());
#ifdef HACK_TIMED
    HackTimedF hack(context, used);
#endif
    KeptAnswer answer(context, used);
    if (Checked known = exception_needed(used); !known)
        return known;
    if (context.body_waits(used)) {
        DefinitionApart apart(context);
        analyse_waiting(used);
        return done;
    }
    if (used.body() || used.is_deleted())
        return done;
    if (auto of = used.object_class();
        of && of->is_closure() && used.name().is_conversion())
        return LambdaRules(context).define_conversion(used);
    if (!used.specialization() && !used.instantiated_from())
        return done;
    Instantiation before = used.instantiation();
    bool hack_copy = false;
    if (hack_sema && before == Instantiation::Defining && used.constexpr_kind() != ConstexprKind::None && hack_others(used)) {
        if (!hack_holding()) {
            const double from = hack_ms();
            while (used.instantiation() == Instantiation::Defining) {
                __builtin_ia32_pause();
                if (hack_ms() - from > 100)
                    hack_give_up("bodies wait for each other");
            }
            return define(used);
        }
        /* (that thread may wait for this one's lock: a body of its own) */
        hack_copies++;
        hack_copy = true;
    } else if (before != Instantiation::NotBegun && before != Instantiation::Used)
        return instantiation_state(before);
    /* [temp.expl.spec]/1: an explicit specialization's definition is its
       own, never the template's */
    if (used.explicitly() == Explicitly::Specialized)
        return done;
    /* a member template's specialization named in the class template
       itself depends on the class's parameters still: nothing to
       instantiate (but what the template's analysis needs of it) */
    /* (a constexpr one's is what a constant evaluation in the template may
       ask; not of a class with parameter packs, whose expansions the body
       may mix with its own, [temp.variadic]/5) */
    if (!used.has_undeduced_return() && of_class_pattern(used) &&
        (used.constexpr_kind() == ConstexprKind::None ||
         of_class_with_packs(used)))
        return done;
    /* [temp.explicit]/14: after an explicit instantiation declaration
       the definition is another unit's, and a use instantiates nothing;
       but "an explicit instantiation declaration of such an entity", an
       inline function, "has no other normative effect"; [impl.clang]: nor
       of a constexpr one, for constant evaluation, or one whose return
       type is deduced from it */
    if (used.explicitly() == Explicitly::InstantiatedElsewhere &&
        used.constexpr_kind() == ConstexprKind::None &&
        !used.is_declared_inline() && !used.has_undeduced_return() &&
        !used.symbol_attributes().always_inline &&
        !(used.instantiated_from() &&
          used.instantiated_from()->symbol_attributes().always_inline))
        return done;
    Diagnostics::Reported outside_immediate_context(context);
    Specializations published(context);
    {
        HackLock hack;
        if (hack_sema && used.instantiation() != before && !hack_copy)
            return define(used);
        if (!hack_copy)
            published.instantiation(used, Instantiation::Defining);
    }
    HackDefining hack_defining(used);
    /* [temp.pre]/6: no template has C linkage, wherever it is used */
    LinkageSpecified linkage(context, false, false);
    /* (whatever the use that needs it is part of) */
    DefinitionApart apart(context);
    Checked made = defaulted_validly(used);
    if (made)
        made = instantiate_definition(used, Needed::Definition);
    Instantiation state = Instantiation::Defined;
    if (!made && made.failure().why == Failure::Diagnosed)
        state = Instantiation::Diagnosed;
    else if (!made)
        state = Instantiation::Unsupported;
    /* [temp.point]/7: its template may be defined later */
    else if (!used.body() && !used.is_deleted())
        state = Instantiation::NotBegun;
    published.instantiation(used, state);
    return made;
}

/* a function whose definition is made where it is used: an instantiation's,
   or that of a defaulted assignment operator ([dcl.fct.def.default]/5) */
static bool awaits_definition(const Context &context, Function f)
{
    if (f.instantiated_from() || context.body_waits(f))
        return true;
    return SpecialMemberRules::is_copy_member(f) && f.is_defaulted() &&
           !f.is_deleted() && !f.body();
}

/* [basic.def.odr]/7: the virtual functions of templates' instantiations that
   the virtual tables of `most_derived` have from the base classes of `at` no
   object is marked made of, their constructors being another unit's */
static void inherited_virtual_functions(const Context &context,
                                        Class most_derived,
                                        const SubobjectPlace &at,
                                        VirtualBasesMet &met,
                                        OwnedArray<Function> &out)
{
    for (BaseClass base : at.of.bases()) {
        Class of = base.base;
        if (!of.is_polymorphic() || (base.virtual_ && !met.insert(of.index())))
            continue;
        SubobjectPlace place = base_place(at, base);
        if (!of.is_marked_constructed()) {
            OwnedArray<VirtualMember> members;
            virtual_members(place, members);
            for (const VirtualMember &member : members) {
                if (member.destructor || !member.function ||
                    member.function->is_pure() ||
                    !awaits_definition(context, *member.function))
                    continue;
                auto last = final_overrider(most_derived, member);
                if (last.function == member.function)
                    out.append(*member.function);
            }
        }
        inherited_virtual_functions(context, most_derived, place, met, out);
    }
}

/* (Itanium C++ ABI, 2.6.2: with the virtual tables of a class goes a
   construction virtual table for each base class with virtual bases, which has
   that class's own functions, its destructor among them; each once, however
   many classes derive from it) */
void TemplateRules::define_construction_tables(Class of, Location at,
                                               ClassesMet &defined)
{
    for (BaseClass base : of.bases()) {
        Class constructed = base.base;
        if (!constructed.is_polymorphic() || !constructed.has_virtual_bases() ||
            !defined.insert(constructed.index()))
            continue;
        OwnedArray<Function> inherited;
        VirtualBasesMet met;
        inherited_virtual_functions(
            context, constructed,
            {.of = constructed, .in = none_value, .within = 0}, met, inherited);
        for (Function f : inherited)
            define_constructed_member(f, at);
        context.mark_constructed(constructed, at);
        define_construction_tables(constructed, at, defined);
    }
}

/* [temp.inst]/11: the destructors and virtual functions of the classes a
   program makes objects of, from the `next`th on */
void TemplateRules::define_constructed_members(uint32_t &next)
{
    HackShare hack_share(12);
    ClassesMet tables_defined;
    /* (a body defined may make more) */
    while (next < context.constructed_count()) {
        ConstructedClass made = context.constructed(next++);
        /* (the unit makes no object of a class it does not have) */
        if (context.is_beyond_unit(made.class_))
            continue;
        /* [class.dtor]/16: its virtual destructor calls it */
        if (auto freed = made.class_.deallocation(); freed && freed->function)
            (void)use(*freed->function, made.at);
        auto key = made.class_.key_function();
        bool tables = made.class_.is_polymorphic() &&
                      (!key || key->body() || made.class_.has_module_tables());
        if (tables) {
            VirtualBasesMet met;
            OwnedArray<Function> inherited;
            inherited_virtual_functions(
                context, made.class_,
                {.of = made.class_, .in = none_value, .within = 0}, met,
                inherited);
            for (Function f : inherited)
                define_constructed_member(f, made.at);
            define_construction_tables(made.class_, made.at, tables_defined);
        }
        for (Declaration d : made.class_.members()) {
            auto f = d.as_function();
            if (!f || !awaits_definition(context, *f))
                continue;
            /* [basic.def.odr]/7: "A virtual member function is odr-used if
               it is not pure"; [class.dtor]/12: a destructor, pure too */
            bool used = f->is_virtual() && !f->is_pure();
            if (f->name().is_destructor())
                used = made.use != ObjectUse::Made || f->is_virtual();
            /* (a defaulted assignment operator only by the table) */
            if (SpecialMemberRules::is_copy_member(*f) && f->is_defaulted())
                used = used && tables;
            if (used)
                define_constructed_member(*f, made.at);
        }
    }
}

void TemplateRules::define_constructed_member(Function member, Location at)
{
    /* [dcl.fct.def.default]/5: a defaulted assignment operator is defined
       implicitly where it is odr-used */
    if (SpecialMemberRules::is_copy_member(member) && member.is_defaulted()) {
        if (!member.is_deleted())
            (void)SpecialMemberRules(context).define_defaulted(member);
        return;
    }
    if (hack_sema && !member.has_undeduced_return()) {
        define_later(member, at);
        return;
    }
    /* (a failure is reported, and the function's state) */
    Checked defined = define(member);
    if (!defined && defined.failure().why == Failure::Diagnosed)
        context.note(at,
                     "in instantiation of member function '{}' "
                     "requested here",
                     Declaration(member));
}

Checked TemplateRules::instantiation_state(Instantiation state) const
{
    /* (failed before, and reported then) */
    if (state == Instantiation::Diagnosed)
        return Failed{Failure::Diagnosed};
    if (state == Instantiation::Unsupported)
        return Failed{Failure::Unsupported};
    /* (a recursive use while it is made: it is the one being made) */
    return done;
}

/* [temp.point]/7: "for any such specialization ..., in addition to the
   points of instantiation described above, the point immediately following
   the declaration-seq of the translation-unit ... is also considered a
   point of instantiation"; [impl.clang]: the one taken, but for a constexpr
   function, whose definition a constant expression may need at once */
Checked TemplateRules::use(Function used, Location at)
{
    HackShare hack_share(9);
    /* ([temp.inst]/4: a templated entity's own definition uses nothing: each
       instantiation of it does; a return type to deduce is needed in it) */
    if (context.scope().is_templated() && !used.has_undeduced_return())
        return done;
    /* ([impl.clang]: an object's call is at its parenthesis) */
    if (used.name() ==
        Name::operator_of(PreprocessingOpOrPunc::LeftParenthesis))
        at = context.within.callee_start.value_or(at);
    LinkageRules(context).use(used, at);
    LinkageRules(context).computed(used);
    Context::UsedInstantiation use{.function = used.index(),
                                   .depth = context.instantiation_depth,
                                   .at = at};
    /* (a constant evaluation defines it when it calls it) */
    if (context.body_waits(used)) {
        if (!context.within.unevaluated && !context.nesting.discarded)
            define_later(used, at);
        return done;
    }
    if (context.several_module_units() && !used.body() &&
        !context.within.unevaluated && !context.nesting.discarded)
        context.used_undefined_yet.insert(used.index());
    if (used.is_defaulted() && !context.within.unevaluated) {
        /* ([dcl.fct.def.default]/5: a defaulted function is implicitly
           defined when it is odr-used: so are the functions it calls) */
        if (context.comparing)
            context.comparison_uses.append(
                {.comparison = *context.comparing, .of = use});
        else
            use_compared(used, at);
    }
    /* ([temp.inst]/8: not for an unevaluated operand; one that a constant
       expression in it evaluates is defined then,
       Context::define_function; nor for a defaulted comparison, whose
       definition waits for its use) */
    bool made = used.specialization() || used.instantiated_from();
    bool evaluated = !context.within.unevaluated &&
                     !(context.comparing && made) &&
                     used.constexpr_kind() != ConstexprKind::None;
    /* ([impl.clang]: a local class's not in the middle of another
       instantiation, which it may call: [dcl.spec.auto]/11) */
    auto of = used.object_class();
    if (of && of->local_type() && context.instantiation_depth && made)
        evaluated = false;
    /* (a member template's specialization of the class template itself
       depends on its parameters still: a call there needs no body, and a
       constant expression there that evaluates it defines it then) */
    if (!used.has_undeduced_return() && of_class_pattern(used))
        return done;
    if (hack_sema && !used.has_undeduced_return())
        evaluated = false;
    if (evaluated || used.has_undeduced_return())
        if (Checked defined = define_at(used, at); !defined || used.body())
            return defined;
    /* ([basic.def.odr]/2: an expression in a discarded statement is not
       potentially evaluated, so it odr-uses nothing) */
    if (context.within.unevaluated || context.nesting.discarded ||
        used.body() || used.instantiation() != Instantiation::NotBegun || !made)
        return done;
    if (context.comparing) {
        context.comparison_uses.append(
            {.comparison = *context.comparing, .of = use});
        return done;
    }
    define_later(used, at);
    return done;
}

Checked TemplateRules::use_called(Function used, Location at)
{
    uint32_t next = context.used_instantiations.size();
    bool waits = context.within.used_later && !context.comparing &&
                 used.instantiation() == Instantiation::NotBegun;
    if (Checked checked = use(used, at); !checked || !waits)
        return checked;
    /* (use's last step, taken back: it made nothing else of the call) */
    if (used.instantiation() != Instantiation::Used)
        return done;
    if (context.used_instantiations.size() != next + 1)
        return done;
    context.default_uses.append(context.used_instantiations[next]);
    context.used_instantiations.truncate(next);
    Specializations(context).instantiation(used, Instantiation::NotBegun);
    return done;
}

void TemplateRules::use_default(Expression value)
{
    auto found = context.uses_of_default.find(value.index().hashed());
    if (found == context.uses_of_default.end())
        return;
    Context::DefaultUses uses = found->second;
    for (uint32_t i = uses.first; i < uses.first + uses.count; i++) {
        Context::UsedInstantiation one = context.default_uses[i];
        /* (one default in another: used when that is) */
        if (context.within.used_later)
            context.default_uses.append(one);
        else if (auto variable =
                     context.declaration(one.function).as_variable())
            use_of_default(*variable, one.at);
        else
            define_later(*context.declaration(one.function).as_function(),
                         one.at);
    }
}

/* (a definition whether or not the default is evaluated here, as a
   function's) */
void TemplateRules::use_of_default(Variable used, Location at)
{
    odr_use(used, at);
    if (used.specialization())
        (void)initialized_late(used, at);
    else
        define_later(used);
}

void TemplateRules::define_later(Function used, Location at)
{
    if (context.body_waits(used)) {
        Context::WaitingBody &waiting =
            context.waiting_bodies.find(used.index().hashed())->second;
        if (waiting.foreign)
            return;
        if (!waiting.asked)
            context.used_instantiations.append(
                {.function = used.index(),
                 .depth = context.instantiation_depth,
                 .at = at,
                 .within = context.defining_use});
        waiting.asked = true;
        return;
    }
    if (used.body() || used.instantiation() != Instantiation::NotBegun ||
        (!used.specialization() && !used.instantiated_from()) ||
        of_class_pattern(used))
        return;
    Specializations(context).instantiation(used, Instantiation::Used);
    context.used_instantiations.append({.function = used.index(),
                                        .depth = context.instantiation_depth,
                                        .at = at,
                                        .within = context.defining_use});
}

/* [ext:gnu_attributes] a member function with the attribute used is defined
   with its class's specialization, though nothing uses it */
void TemplateRules::define_kept_members(Class made)
{
    for (Declaration member : made.members()) {
        auto function = member.as_function();
        if (!function)
            continue;
        if (auto pattern = function->instantiated_from();
            pattern && pattern->symbol_attributes().used)
            define_later(*function, needed_at.value_or(made.where()));
    }
}

/* the functions a defaulted comparison calls, used now that it is (one
   itself a defaulted comparison uses its own) */
void TemplateRules::use_compared(Function comparison, Location at)
{
    OwnedArray<DeclarationIndex> used;
    used.append(comparison.index());
    for (uint32_t next = 0; next < used.size(); next++) {
        ComparisonRules::needed(
            context, *context.declaration(used[next]).as_function(), at);
        for (Context::ComparisonUse &one : context.comparison_uses) {
            if (!(one.comparison == used[next]) || one.taken)
                continue;
            one.taken = true;
            Function called =
                *context.declaration(one.of.function).as_function();
            if (called.is_defaulted())
                used.append(called.index());
            if (called.body() ||
                called.instantiation() != Instantiation::NotBegun)
                continue;
            Specializations(context).instantiation(called, Instantiation::Used);
            {
                one.of.within = context.defining_use;
                context.used_instantiations.append(one.of);
            }
        }
    }
}

void TemplateRules::note_requested(Declaration used, Location at)
{
    auto f = used.as_function();
    if (!f)
        return;
    /* (a closure's conversion function is no template's) */
    if (auto of = f->object_class();
        of && of->is_closure() && f->name().is_conversion())
        return;
    if (auto made = f->specialization()) {
        DiagnosticText name;
        context.append_qualified_name(name, used);
        context.append_template_arguments(name, *made);
        context.note(at,
                     "in instantiation of function template specialization "
                     "'{}' requested here",
                     name.text());
    } else {
        context.note(at,
                     "in instantiation of member function '{}' requested here",
                     used);
    }
}

Checked TemplateRules::define_at(Function used, Location at)
{
    /* (reported once, with the use that instantiated it) */
    Instantiation before = used.instantiation();
    uint32_t errors = context.errors();
    bool waited = context.body_waits(used);
    Checked defined = define(used);
    if (waited)
        return defined;
    /* (a body goes on after some errors) */
    bool diagnosed = context.errors() != errors;
    if (!defined)
        diagnosed = defined.failure().why == Failure::Diagnosed;
    if (!diagnosed ||
        (before != Instantiation::NotBegun && before != Instantiation::Used))
        return defined;
    note_requested(Declaration(used), at);
    return defined;
}

/* whether what `f` is instantiated from has a body that failed */
static bool failed_origin(Function f)
{
    for (Optional<Declaration> from = Declaration(f); from;) {
        auto function = from->as_function();
        if (!function)
            return false;
        if (function->has_failed_body())
            return true;
        if (auto s = function->specialization())
            from = TemplateRules::origin(s->of()).pattern();
        else
            from = function->instantiated_from();
    }
    return false;
}

void TemplateRules::undefined_instantiation(Declaration entity, Location at)
{
    const char *what = "static data member";
    auto f = entity.as_function();
    if (f) {
        what = "member function";
        if (failed_origin(*f))
            return;
    }
    if (f && f->specialization()) {
        Template of = f->specialization()->of();
        context.ill_formed(at, "temp.explicit",
                           "explicit instantiation of undefined function "
                           "template '{}'",
                           of.name());
        context.note(origin(of).where(), "explicit instantiation refers here");
        return;
    }
    auto from = entity.instantiated_from();
    auto of = entity.scope().owner();
    if (!of || !of->as_class())
        return;
    context.ill_formed(at, "temp.explicit",
                       "explicit instantiation of undefined {} '{}' of class "
                       "template '{}'",
                       what, entity.name(), Type::of_class(*of->as_class()));
    if (from)
        context.note(from->where(), "explicit instantiation refers here");
}

/* HACK: always_inline or gnu_inline, its own or its pattern's */
static bool hack_inlines(Declaration entity)
{
    if (auto kept = entity.kept_attributes(); kept && (kept->always_inline || kept->gnu_inline))
        return true;
    if (auto pattern = entity.instantiated_from(); pattern && hack_inlines(*pattern))
        return true;
    if (auto f = entity.as_function())
        if (auto made = f->specialization())
            if (auto pattern = made->of().pattern())
                return hack_inlines(*pattern);
    return false;
}

extern double hack_waited[hack_most];
extern uint64_t hack_holds[40], hack_times[40];

/* the bodies that wait, on threads */
void TemplateRules::hack_define_used()
{
    struct Round {
        Context &main;
        Context *workers[hack_most] = {};
        std::atomic<uint32_t> next = 0, active = 0;
        Optional<const SyntaxContext &> syntax;
        double busy[hack_most] = {};
    } round{.main = context, .syntax = syntax_ambient};
    const double start = hack_ms();
    context.hack_share(true);
    context.hack_tables(hack_width, true);
    if (port::task_budget() < hack_width)
        port::task_budget_set(hack_width);
    hack_threaded = hack_sema = true;
    const double ready = hack_ms();
    uint32_t next_class = 0;
    do {
        port::task_parallel_for(static_cast<size_t>(hack_width), hack_width, [](void *arg, size_t i) {
            Round &r = *static_cast<Round *>(arg);
            hack_me = hack_segment = static_cast<int>(i) + 1;
            const Optional<const SyntaxContext &> saved = syntax_ambient;
            syntax_ambient = r.syntax;
            if (!r.workers[i])
                r.workers[i] = new (common::OwnedPlacement{}, CountedHeap::allocate_zeroed(sizeof(Context))) Context(r.main);
            Context &mine = *r.workers[i];
            for (;;) {
                /* (who is at work first: it may append until it is done) */
                const uint32_t working = r.active.load();
                uint32_t at = r.next.load();
                if (at >= r.main.used_instantiations.hack_size()) {
                    if (!working)
                        break;
                    __builtin_ia32_pause();
                    continue;
                }
                r.active++;
                if (!r.next.compare_exchange_strong(at, at + 1)) {
                    r.active--;
                    continue;
                }
                const double from = hack_ms();
                TemplateRules(mine).hack_define(at);
                r.busy[i] += hack_ms() - from;
                r.active--;
            }
            syntax_ambient = saved;
            hack_me = hack_segment = 0;
        }, &round, 0);
        /* (the first segment's thread is at rest) */
        hack_segment = 1;
        define_constructed_members(next_class);
        hack_segment = 0;
    } while (round.next.load() < context.used_instantiations.size());
    hack_threaded = hack_sema = false;
    context.hack_tables(hack_width, false);
    context.hack_share(false);
    if (getenv("HACK_SAY")) {
        fprintf(stderr, "sema: %u bodies (%u twice), ready %.1f all %.1f ms; busy(waited)", round.next.load(), hack_copies.load(), ready - start, hack_ms() - start);
        for (int i = 0; i < hack_width; i++) {
            fprintf(stderr, " %.0f(%.0f)", round.busy[i], hack_waited[i + 1]);
            hack_waited[i + 1] = 0;
        }
        fprintf(stderr, "\n");
        for (int i = 0; i < 40; i++)
            if (hack_times[i])
                fprintf(stderr, "  site %d: %lu holds, %.1f Mcycles\n", i, hack_times[i], static_cast<double>(hack_holds[i]) * 1e-6);
    }
}

void TemplateRules::hack_define(uint32_t at)
{
    const Context::UsedInstantiation used = context.used_instantiations[at];
    Restore<uint32_t> deeper(context.instantiation_depth, used.depth);
    Restore<uint32_t> within(context.defining_use, at + 1);
    Declaration entity = context.declaration(used.function);
    if (auto variable = entity.as_variable()) {
        (void)define(*variable);
        if (used.required && !variable->is_defined())
            undefined_instantiation(entity, used.at);
        return;
    }
    Checked defined = define_at(*entity.as_function(), used.at);
    if (!defined)
        hack_give_up("a body failed");
    if (used.required && !entity.as_function()->body())
        undefined_instantiation(entity, used.at);
}

void TemplateRules::define_used(bool at_end)
{
    if (at_end && hack_width > 1 && context.storage_room()) {
        hack_define_used();
        return;
    }
    /* (each definition may use others, and make objects of other classes) */
    uint32_t next = 0;
    uint32_t next_class = 0;
    if (at_end && hack_parts && hack_forks > 1) {
        const uint32_t n = context.used_instantiations.size();
        if (getenv("HACK_SAY"))
            fprintf(stderr, "part %d: %u waiting\n", hack_part, n);
        if (n > 1500) {
            hack_number_closures(context);
            hack_forked = true;
            int me = 0;
            for (int j = 1; j < hack_forks && !me; j++)
                if (fork() == 0)
                    me = j;
            hack_child = me;
            hack_part = me;
            hack_parts = hack_forks;
            uint32_t turn = 0;
            const auto ours = [&] { return static_cast<int>(turn++ % static_cast<uint32_t>(hack_forks)) == me; };
            for (uint32_t i = 1; i < context.next_declaration().hashed(); i++)
                if (hack_split(i))
                    hack_mark(i, !ours());
            for (uint32_t i = 0; i < n; i++) {
                Declaration d =
                    context.declaration(context.used_instantiations[i].function);
                auto f = d.as_function();
                if (!f || f->explicitly() != Explicitly::No || f->is_deleted() || f->is_templated() || hack_split(d.index().hashed()) ||
                    f->constexpr_kind() == ConstexprKind::Consteval || !(f->specialization() || f->instantiated_from()) || hack_inlines(d) ||
                    ((f->is_constructor() || f->name().is_destructor()) && f->object_class()->has_virtual_bases()))
                    continue;
                const bool mine = ours();
                hack_mark(d.index().hashed(), !mine);
                if (mine)
                    context.hack_forced.append(d.index());
            }
        }
    }
    do {
        while (next < context.used_instantiations.size()) {
            Context::UsedInstantiation used =
                context.used_instantiations[next++];
            Restore<uint32_t> deeper(context.instantiation_depth, used.depth);
            Declaration entity = context.declaration(used.function);
            if (hack_foreign(used.function.hashed()) && entity.as_function())
                continue;
            Restore<uint32_t> within(context.defining_use, next);
            if (auto variable = entity.as_variable()) {
                (void)define(*variable);
                if (at_end && used.required && !variable->is_defined())
                    undefined_instantiation(entity, used.at);
                continue;
            }
            uint32_t errors = context.errors();
            Checked defined = define_at(*entity.as_function(), used.at);
            /* each use that led to what failed is where it was requested */
            if (context.errors() != errors)
                for (uint32_t outer = used.within; outer;) {
                    Context::UsedInstantiation by =
                        context.used_instantiations[outer - 1];
                    note_requested(context.declaration(by.function), by.at);
                    outer = by.within;
                }
            if (at_end && defined && used.required &&
                !entity.as_function()->body())
                undefined_instantiation(entity, used.at);
        }
        define_constructed_members(next_class);
    } while (next < context.used_instantiations.size());
}

Checked TemplateRules::may_nest(Location at)
{
    if (port::stack_guard_low())
        return context.not_yet(at, "temp.inst",
                               "an instantiation nested deeper than the "
                               "stack allows");
    if (context.instantiation_depth <= context.template_depth())
        return done;
    /* (no substitution failure, wherever it happens) */
    Diagnostics::Reported outside_immediate_context(context);
    return context.ill_formed(at, "temp.inst",
                              "recursive template instantiation "
                              "exceeded maximum depth of {}",
                              context.template_depth());
}

/* `pattern`, a default argument of `used`, instantiated: its closure types are
   the function's.  [impl.clang]: written in its class they are the default
   argument's, else of the function, numbered when it is inline */
static Analysed<Expression> argument_instance(Context &context, Function used,
                                              uint32_t place, bool in_class,
                                              Substitution &substitution,
                                              Expression pattern)
{
    if (auto kept = context.closure_argument(pattern, used);
        kept && !context.within.unevaluated)
        return *kept;
    ClosureIndex closures = context.next_closure();
    Restore<bool> instantiates(context.within.instantiates_argument, true);
    Optional<DeclarationIndex> in;
    if (auto function = context.enclosing_function())
        in = function->index();
    Restore<Optional<DeclarationIndex>> used_in(context.within.argument_used_in,
                                                in);
    /* (a closure type of it is written in the class, whose members it names) */
    Scope region = context.scope();
    if (Optional<Class> of = used.member_of(); of && !of->is_closure())
        region = of->members();
    EnteredScope written_in(context, region);
    auto value = substitution.initializer(pattern);
    bool named = in_class || used.is_inline() ||
                 used.constexpr_kind() != ConstexprKind::None;
    if (!in_class)
        place = 0;
    context.closures_written_in(closures, used, place, !named);
    /* (an unevaluated one uses nothing) */
    if (value && closures.precedes(context.next_closure()) &&
        !context.within.unevaluated)
        context.keep_closure_argument(pattern, used, *value);
    return value;
}

Analysed<Expression>
TemplateRules::function_default_argument(Function used, uint32_t place,
                                         Expression pattern)
{
    HackShare hack_share(34);
    /* (a default argument's call may use a default argument) */
    if (Checked room = may_nest(used.where()); !room)
        return room.failure();
    Deeper deeper(context.instantiation_depth);
    InstantiationUnit written_in(context, used.where());
    /* [class.access]/8: "The names in a default argument are bound at the
       point of declaration, and access is checked at that point rather than
       at any points of use of the default argument" */
    DeferredAccessCheck access(context);
    context.used_by.entity = Declaration(used);
    context.used_by.region = used.scope();
    /* [expr.const]/13: in an immediate function context */
    Restore<bool> immediate(context.nesting.immediate,
                            context.nesting.immediate ||
                                used.constexpr_kind() ==
                                    ConstexprKind::Consteval);
    if (Optional<Specialization> specialization = used.specialization()) {
        Template of = specialization->of();
        Substitution substitution(context, used.where(), of.depth(),
                                  *specialization);
        bool of_class = enclose(of, substitution);
        auto written = of.definition().pattern();
        bool in_class = (of_class || used.member_of()) &&
                        (of_class || !written ||
                         !written->as_function()->is_declared_outside());
        return argument_instance(context, used, place, in_class, substitution,
                                 pattern);
    }
    Optional<Class> made = used.class_of_instance();
    /* (a lambda's in a template: the enclosing ones' arguments alone) */
    if (!made)
        return pattern;
    Substitution substitution(context, used.where());
    if (!enclose(*made, substitution))
        return pattern;
    return argument_instance(context, used, place, true, substitution, pattern);
}

/* [temp.inst]/4: `used`'s definition, from its template's or its class
   template's member's */
void TemplateRules::analyse_waiting(Function pattern)
{
    auto found = context.waiting_bodies.find(pattern.index().hashed());
    if (found == context.waiting_bodies.end())
        return;
    if (hack_sema && std::atomic_ref(found->second.hack_state).load(std::memory_order_acquire) == 2)
        return;
    HackShare hack_share(17);
    Context::WaitingBody waiting = found->second;
    /* (the table keeps its places while others read it) */
    uint32_t &state = found->second.hack_state;
    if (state)
        return;
    if (hack_sema)
        state = 1;
    else
        context.waiting_bodies.erase(pattern.index().hashed());
    struct Analysed { uint32_t &state; ~Analysed() { if (hack_sema) std::atomic_ref(state).store(2, std::memory_order_release); } } analysed_now{state};
    /* (before its analysis: an instantiation within it may read it) */
    context.waited_bodies.try_emplace(pattern.index().hashed(), waiting.next);
    Restore<Optional<Context::WaitedBody>> analysing(
        context.waiting_body,
        Context::WaitedBody{.next = waiting.next,
                            .token = waiting.at.token_number()});
    DefinitionApart apart(context);
    /* (it is no part of the body whose instantiation needs it) */
    Restore<Optional<Function>> instantiated(context.body_instantiated,
                                             none_value);
    Restore<Optional<Context::LambdaBody &>> lambda(context.lambda_body,
                                                    none_value);
    Restore<bool> none(context.instantiating, false);
    Restore<uint32_t> nested(context.instantiation_depth, 0);
    Restore<uint32_t> use(context.defining_use, 0);
    InstantiationUnit written_in(context, context.location(waiting.body));
    EnteredScope in(context, waiting.around);
    /* (where the names of its lambdas are written) */
    Restore<SyntaxElement> analysed(context.analysed_declaration, waiting.body);
    DeclarationRules declarations(context);
    auto body = FunctionDefinitionRules(declarations)
                    .function_body(syntax::FunctionBody(waiting.body),
                                   waiting.return_type, waiting.parameters,
                                   waiting.function, waiting.at);
    if (!body)
        waiting.function.body_not_analysed(context);
}

void TemplateRules::analyse_waiting_origins(Function used)
{
    if (context.waiting_bodies.empty())
        return;
    for (Optional<Declaration> from = Declaration(used); from;) {
        auto function = from->as_function();
        if (!function)
            return;
        analyse_waiting(*function);
        if (auto s = function->specialization()) {
            if (auto defined = s->of().definition().pattern())
                if (auto f = defined->as_function())
                    analyse_waiting(*f);
            from = origin(s->of()).pattern();
        } else {
            from = function->instantiated_from();
        }
    }
}

Checked TemplateRules::instantiate_definition(Function used, Needed needed)
{
    if (needed == Needed::Definition)
        analyse_waiting_origins(used);
    ImmediateAccess immediate(context);
    Optional<Specialization> specialization = used.specialization();
    Optional<Declaration> member = used.instantiated_from();
    if (specialization) {
        Template of = specialization->of();
        /* [temp.expl.spec]/2: a specialization written in the class
           template, of this specialization's member template, is its
           definition, with the class's arguments */
        if (auto kept = class_scope_specialization(*specialization)) {
            /* (declared alone: another definition cannot follow) */
            if (!kept->body() && needed == Needed::Definition)
                return done;
            Substitution of_class(context, kept->where());
            Optional<Class> in = used.member_of();
            if (!in || !enclose(*in, of_class))
                return context.not_yet(used.where(), "temp.inst",
                                       "this function's definition");
            return instantiate_needed(of_class, used, *kept, needed);
        }
        /* (a template known by a friend declaration only) */
        if (!of.pattern())
            return done;
        of = of.definition();
        Function pattern = *of.pattern()->as_function();
        if (needed == Needed::Definition)
            if (Checked allowed =
                    AccessRules(context).check_specialization(used, pattern);
                !allowed)
                return allowed;
        /* [temp.friend]: one a friend declaration of a class template
           declared, defined outside it: of its own parameters alone, written
           below no others */
        bool outside = needed == Needed::Definition && pattern.body() &&
                       pattern.friend_of_instance();
        uint16_t of_depth = of.depth();
        if (outside)
            of_depth = 0;
        Substitution substitution(context, pattern.where(), of_depth,
                                  *specialization);
        /* [temp.mem]/1: of a class template specialization's member
           template, the body is the class template's member template's,
           with the class's arguments too */
        if (!outside && enclose(of, substitution)) {
            /* (a friend template of a class template: its own pattern) */
            if (auto member_pattern = pattern.instantiated_from();
                member_pattern && !pattern.body())
                pattern = *member_pattern->as_function();
        }
        return instantiate_needed(substitution, used, pattern, needed);
    }
    /* [temp.inst]/4: a member function of a class template
       specialization, from the template's member */
    /* (a friend definition's: with the class that befriends it) */
    Optional<Class> in = used.class_of_instance();
    if (!in)
        return context.not_yet(used.where(), "temp.inst",
                               "this function's definition");
    /* (a template known by a friend declaration only) */
    if (!member || !member->as_function())
        return context.not_yet(used.where(), "temp.inst",
                               "this function's definition");
    Substitution substitution(context, used.where());
    if (!enclose(*in, substitution))
        return context.not_yet(used.where(), "temp.inst",
                               "this function's definition");
    if (needed == Needed::Definition)
        if (Checked allowed = AccessRules(context).check_specialization(
                used, *member->as_function());
            !allowed)
            return allowed;
    return instantiate_needed(substitution, used, *member->as_function(),
                              needed);
}

bool TemplateRules::of_class_with_packs(Function used)
{
    Scope region = used.specialization()->of().scope();
    for (Optional<Class> in = region.owner()->as_class(); in;) {
        Declaration declared(*in);
        Scope outer = declared.scope().outside_template_parameters();
        for (Declaration d : context.declared_in(outer, declared.name()))
            if (auto t = d.as_template())
                for (TemplateParameter parameter : t->parameters())
                    if (parameter.pack)
                        return true;
        auto owner = outer.owner();
        if (!owner || !owner->as_class())
            break;
        in = owner->as_class();
    }
    return false;
}

bool TemplateRules::of_class_pattern(Function used)
{
    auto made = used.specialization();
    if (!made)
        return false;
    Scope region = made->of().scope();
    return region.kind() == ScopeKind::Class &&
           Declaration(*region.owner()->as_class()).is_pattern();
}

/* the arguments of `kept`, a specialization of a class template's member
   template, with those of the class `sibling` is a member template of */
bool TemplateRules::kept_arguments(Template sibling, Function kept,
                                   ScratchFrame<TemplateArgument> &given)
{
    Substitution of_class(context, kept.where());
    if (!enclose(sibling, of_class))
        return false;
    auto valid = of_class.substituted_complete_arguments(
        kept.specialization()->index(), given);
    return valid && *valid;
}

/* ... whether they satisfy the constraints of that class's member template */
bool TemplateRules::kept_constraints_hold(Template sibling, Function kept)
{
    Template pattern = kept.specialization()->of();
    for (Declaration d : context.declared_in(sibling.scope(), pattern.name())) {
        Optional<Declaration> from = d.instantiated_from();
        if (!d.as_template() || !from || !(*from == Declaration(pattern)))
            continue;
        ScratchFrame<TemplateArgument> given(context.scratch);
        if (!kept_arguments(sibling, kept, given))
            return false;
        Diagnostics::Trap trap(context);
        Checked hold =
            constraints_hold(*d.as_template(), given.span(), kept.where());
        if (trap.sprung())
            trap.answered();
        return static_cast<bool>(hold);
    }
    return false;
}

Optional<Function>
TemplateRules::class_scope_specialization(Specialization made)
{
    Optional<Declaration> member = Declaration(made.of()).instantiated_from();
    if (!member || !member->as_template())
        return none_value;
    ScratchFrame<TemplateArgument> arguments(context.scratch);
    for (TemplateArgument argument : made.arguments())
        arguments.append(argument);
    auto kept =
        Specializations(context).find(*member->as_template(), arguments.span());
    if (kept)
        if (auto f = kept->declaration().as_function();
            f && f->explicitly() == Explicitly::Specialized)
            return *f;
    /* (its arguments the class's are substituted into) */
    for (uint32_t i = 0; i < context.kept_specializations.size(); i++) {
        Context::KeptSpecialization kept_one = context.kept_specializations[i];
        Function of = *context.declaration(kept_one.of).as_function();
        if (!(of.specialization()->of() == *member->as_template()))
            continue;
        ScratchFrame<TemplateArgument> given(context.scratch);
        if (!kept_arguments(made.of(), of, given) ||
            given.size() != arguments.size())
            continue;
        bool same = true;
        for (auto [mine, theirs] : std::views::zip(given, arguments))
            same = same && equivalent(mine, theirs) == Equivalence::Same;
        /* [temp.deduct.decl]/2: ... whose constraints the class's arguments
           satisfy, the first */
        for (uint32_t j = 0; same && j < i; j++)
            if (context.kept_specializations[j].function == kept_one.function)
                same = !kept_constraints_hold(
                    made.of(),
                    *context.declaration(context.kept_specializations[j].of)
                         .as_function());
        if (same)
            return *context.declaration(kept_one.function).as_function();
    }
    return none_value;
}

Checked TemplateRules::define(Enumeration used)
{
    HackShare hack_share(7);
    Optional<Declaration> from = used.instantiated_from();
    if (!from || Declaration(used).is_defined() || !from->is_defined())
        return done;
    if (used.instantiation() != Instantiation::NotBegun)
        return instantiation_state(used.instantiation());
    Substitution substitution(context, used.where());
    Class of = *used.scope().owner()->as_class();
    if (!enclose(of, substitution))
        return context.not_yet(used.where(), "temp.inst",
                               "this member enumeration's definition");
    Specializations published(context);
    published.instantiation(used, Instantiation::Defining);
    Diagnostics::Reported outside_immediate_context(context);
    ImmediateAccess immediate(context);
    DefinitionApart apart(context);
    EnteredScope members(context, of.members());
    Checked made = EnumeratorRules(context).instantiated_enumerators(
        substitution, used, *from->as_enumeration());
    Instantiation state = Instantiation::Defined;
    if (!made && made.failure().why == Failure::Diagnosed)
        state = Instantiation::Diagnosed;
    else if (!made)
        state = Instantiation::Unsupported;
    published.instantiation(used, state);
    return made;
}

Checked TemplateRules::define(Variable used)
{
    HackShare hack_share(6);
    if (used.specialization() && used.is_defined())
        return initialized_late(used, used.where());
    if (used.specialization())
        return define_specialization(used);
    Optional<Declaration> from = used.instantiated_from();
    /* [temp.inst]/1: a potentially-constant variable's initializer is
       instantiated whatever explicit instantiation declaration it has */
    if (!from || used.is_defined() ||
        used.explicitly() == Explicitly::Specialized ||
        (used.explicitly() == Explicitly::InstantiatedElsewhere &&
         !used.is_potentially_constant()))
        return done;
    Instantiation before = used.instantiation();
    Variable pattern = *from->as_variable();
    /* [temp.explicit]/12: the explicit instantiation definition of one whose
       value was used after a declaration left its definition to another unit */
    if (before == Instantiation::Defined && pattern.is_defined() &&
        used.explicitly() == Explicitly::Instantiated)
        context.define_variable(used, pattern.definition_where(), false);
    if (before != Instantiation::NotBegun && before != Instantiation::Used)
        return instantiation_state(before);
    Specializations published(context);
    /* [temp.point]/7: it may be defined later */
    if (!pattern.is_defined()) {
        if (before == Instantiation::NotBegun)
            context.used_instantiations.append(
                {.function = used.index(),
                 .depth = context.instantiation_depth,
                 .at = used.where(),
                 .within = context.defining_use});
        published.instantiation(used, Instantiation::Used);
        return done;
    }
    published.instantiation(used, Instantiation::Defining);
    Diagnostics::Reported outside_immediate_context(context);
    Checked made = instantiate_definition(used, pattern);
    Instantiation state = Instantiation::Defined;
    if (!made && made.failure().why == Failure::Diagnosed)
        state = Instantiation::Diagnosed;
    else if (!made)
        state = Instantiation::Unsupported;
    published.instantiation(used, state);
    return made;
}

Checked TemplateRules::instantiate_definition(Variable used, Variable pattern)
{
    KeptAnswer answer(context, used);
    ImmediateAccess immediate(context);
    Location at = pattern.where();
    Optional<Declaration> owner = used.scope().owner();
    Optional<Class> in;
    if (owner)
        in = owner->as_class();
    if (Checked room = may_nest(at); !room)
        return room;
    Deeper deeper(context.instantiation_depth);
    InstantiationUnit written_in(context, at);
    DefinitionApart apart(context);
    Substitution substitution(context, at);
    if (!in || !enclose(*in, substitution))
        return context.not_yet(at, "temp.inst",
                               "this static data member's definition");
    /* [class.access]/6: its type's names are the member's to use */
    EnteredScope members(context, in->members());
    /* (its bound may be the definition's alone, [dcl.array]/3) */
    auto type_substituted = substitution.type(pattern.type());
    if (!type_substituted)
        return type_substituted.failure();
    if (!*type_substituted)
        return invalid_type(context, at, "temp.inst",
                            "a static data member's type invalid "
                            "with the template's arguments");
    Type type = **type_substituted;
    if (Checked made = complete(type); !made)
        return made.failure();
    Optional<Expression> initializer = pattern.initializer();
    if (!type.is_complete() && !(initializer && type.as_array()))
        return incomplete_variable_type(context, at, type);
    if (Checked checked =
            not_abstract(context, at, type, AbstractUse::Variable);
        !checked)
        return checked;
    context.complete_variable_type(used, type);
    if (used.explicitly() != Explicitly::InstantiatedElsewhere)
        context.define_variable(used, pattern.definition_where(), false);
    /* (one initialized in its class has its value from there) */
    if (used.initializer())
        return done;
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    if (!initializer && pattern.is_initializer_refused())
        return Failed{Failure::Diagnosed};
    if (!initializer) {
        /* [dcl.constexpr]/10 */
        bool constexpr_ = used.is_constexpr();
        if (constexpr_ && !type.element_type().as_class())
            return initialization.not_constant(at, used);
        auto kind = ConstexprKind::None;
        if (constexpr_)
            kind = ConstexprKind::Constexpr;
        if (Checked checked =
                VariableRules::const_initialized(context, at, type, kind);
            !checked)
            return checked;
        auto made =
            initialization.default_initialize(SyntaxElement(), at, type);
        if (!made)
            return made.failure();
        Optional<Expression> value = *made;
        if (constexpr_) {
            if (!value)
                value = Expression(new (context) ValueInitialized(at, type));
            if (Checked checked =
                    initialization.check_constexpr(at, used, *value);
                !checked)
                return checked;
        }
        if (value)
            context.initialize_variable(used, *value);
        return done;
    }
    ClosureIndex closures = context.next_closure();
    auto value = substitution.expression(*initializer);
    if (value.diagnosed())
        initialization.check_omitted_elements(used, at);
    if (!value)
        return value.failure();
    context.closures_written_in(closures, used, 0);
    Expression initial = *value;
    bound_given(used, initial);
    type = used.type();
    if (!(initial.type() == type)) {
        auto converted = initialization.copy_initialize(type, initial);
        if (!converted)
            return converted.failure();
        initial = *converted;
    }
    if (Checked checked = initialization.check_constexpr(at, used, initial);
        !checked)
        return checked.failure();
    if (Checked checked = initialization.check_constinit(at, used, initial);
        !checked)
        return checked.failure();
    context.initialize_variable(used, initial);
    return done;
}

Checked TemplateRules::variable_named(Variable named, Location at)
{
    LinkageRules(context).use(named, at);
    if (named.is_plain_variable())
        return done;
    odr_use(named, at);
    /* (one that a template named first) */
    if (named.specialization() && evaluated_here())
        if (Checked defined = initialized_late(named, at); !defined)
            return defined;
    if (!named.instantiated_from() || named.is_defined())
        return done;
    bool unused = context.within.unevaluated ||
                  (!evaluated_here() && !named.is_potentially_constant() &&
                   !named.is_constinit());
    if (unused && named.type().is_complete())
        return done;
    /* [temp.point]/7: of a static data member that no constant expression
       reads and whose type its declaration gives, "the end of the
       translation unit is also considered a point of instantiation": there,
       as [impl.clang], what its initializer names may be complete */
    if (named.is_potentially_constant() || named.is_constinit() ||
        !named.type().is_complete() || named.specialization())
        return define(named);
    define_later(named);
    return done;
}

/* its definition is instantiated at the end of the translation unit */
void TemplateRules::define_later(Variable used)
{
    if (used.is_defined() || !used.instantiated_from() ||
        used.instantiation() != Instantiation::NotBegun)
        return;
    context.used_instantiations.append({.function = used.index(),
                                        .depth = context.instantiation_depth,
                                        .at = used.where(),
                                        .within = context.defining_use});
    Specializations(context).instantiation(used, Instantiation::Used);
}

/* [basic.def.odr]/2, /10: what is named here is used here: not in an
   unevaluated operand or a discarded statement, nor in a template's own
   definition, whose instantiations use it, nor in a default argument or a
   default member initializer, whose uses do */
bool TemplateRules::evaluated_here()
{
    return !context.within.unevaluated && !context.nesting.discarded &&
           !context.within.used_later && !context.scope().is_templated();
}

/* a template's variable is named `at` */
void TemplateRules::odr_use(Variable named, Location at)
{
    HackShare hack_share(14);
    if (!named.instantiated_from() && !named.specialization())
        return;
    if (evaluated_here()) {
        if (context.is_used_variable.insert(named.index()))
            context.used_variables.append(named.index());
        return;
    }
    if (context.within.used_later && !context.within.unevaluated &&
        !context.nesting.discarded && !context.scope().is_templated())
        context.default_uses.append({.function = named.index(),
                                     .depth = context.instantiation_depth,
                                     .at = at});
}

Checked TemplateRules::instantiate_needed(Substitution &substitution,
                                          Function used, Function pattern,
                                          Needed needed)
{
    if (needed == Needed::Definition)
        return instantiate_body(substitution, used, pattern);
    if (needed == Needed::Conditions)
        return substituted_conditions(substitution, used, pattern);
    return instantiate_exception(substitution, used, pattern);
}

void TemplateRules::bind_parameters(Substitution &substitution,
                                    ParameterList definition, Scope pattern,
                                    const OwnedArray<uint32_t> &counts)
{
    /* (the named parameters, in order, in both scopes) */
    auto from = pattern.begin();
    auto to = context.scope().begin();
    uint32_t i = 0;
    for (Parameter written : definition) {
        uint32_t count = counts[i++];
        if (!written.name)
            continue;
        while (!(*from).as_variable())
            ++from;
        Declaration parameter = *from;
        ++from;
        if (!written.type.as_pack_expansion()) {
            substitution.rename(parameter, *to);
            ++to;
            continue;
        }
        substitution.rename_pack(parameter);
        for (uint32_t k = 0; k < count; k++) {
            substitution.pack_element(*to);
            ++to;
        }
    }
}

/* (named as the definition names them: [temp.over.link]/5, an earlier
   declaration's names do not matter; the elements of a function parameter
   pack each by its name) */
FunctionParameters
TemplateRules::named_parameters(Function used, ParameterList definition,
                                const OwnedArray<uint32_t> &counts)
{
    FunctionParameters named = context.parameters_start();
    named.qualify_as(used.declared_parameters());
    auto made = used.parameters().begin();
    uint32_t i = 0;
    for (Parameter written : definition) {
        uint32_t count = counts[i++];
        for (uint32_t k = 0; k < count; k++) {
            context.add_parameter(named,
                                  {.type = (*made).type,
                                   .where = written.where,
                                   .name = written.name,
                                   .object_size = (*made).object_size,
                                   .lifetimebound = (*made).lifetimebound,
                                   .alignment = (*made).alignment,
                                   .null_argument = (*made).null_argument});
            ++made;
        }
    }
    return named;
}

Checked TemplateRules::instantiate_exception(Substitution &substitution,
                                             Function used, Function pattern)
{
    ExceptionSpecificationIndex at = *used.declared_parameters().exception;
    ParameterList written = pattern.parameters();
    ExceptionSpecification made;
    switch (written.exception_state()) {
    case ExceptionState::Known:
        made = {.state = ExceptionState::Known,
                .non_throwing = written.non_throwing()};
        break;
    /* (the class of the pattern is being defined: still not there) */
    case ExceptionState::Unparsed:
    case ExceptionState::Uninstantiated:
        made = {.state = ExceptionState::Uninstantiated};
        break;
    case ExceptionState::Finding:
    case ExceptionState::Diagnosed:
    case ExceptionState::Unsupported:
        return ExpressionRules(context).exception_unknown(used.where(),
                                                          pattern);
    case ExceptionState::Dependent: {
        if (context.instantiation_depth > context.template_depth())
            return context.ill_formed(pattern.where(), "temp.inst",
                                      "recursive template instantiation "
                                      "exceeded maximum depth of {}",
                                      context.template_depth());
        Deeper deeper(context.instantiation_depth);
        InstantiationUnit written_in(context, pattern.where());
        DefinitionApart apart(context);
        EnteredScope template_scope(context, pattern.scope());
        OwnedArray<uint32_t> counts;
        if (Checked counted = substitution.parameter_counts(
                written, used.declared_parameters().count, counts);
            !counted)
            return counted;
        FunctionScope scope(
            context, used.return_type(), used.parameters(), used,
            context.parameter_list(named_parameters(used, written, counts)));
        bind_parameters(substitution, written, *written.declarator_scope(),
                        counts);
        Expression argument = written.dependent_exception();
        auto value = substitution.initializer(argument);
        if (!value)
            return value.failure();
        auto found = ExpressionRules(context).exception_specification(
            argument.where(), *value);
        if (!found)
            return found.failure();
        made = *found;
        /* (a pattern still: a lambda-expression's of an alias) */
        if (made.state == ExceptionState::Dependent)
            context.set_declarator_scope(used, context.scope());
        break;
    }
    }
    context.set_exception_specification(at, made);
    return done;
}

Checked TemplateRules::substituted_conditions(Substitution &substitution,
                                              Function used, Function pattern)
{
    DefinitionApart apart(context);
    EnteredScope template_scope(context, pattern.scope());
    ParameterList named = pattern.parameters();
    OwnedArray<uint32_t> counts;
    if (Checked counted = substitution.parameter_counts(
            named, used.declared_parameters().count, counts);
        !counted)
        return counted;
    FunctionScope scope(
        context, used.return_type(), used.parameters(), used,
        context.parameter_list(named_parameters(used, named, counts)));
    FunctionParameters declared = pattern.declared_parameters();
    if (declared.conditions) {
        auto made =
            substituted_list(substitution, *declared.conditions, named, counts);
        if (!made)
            return made.failure();
        context.set_conditions(used, *made);
    }
    if (declared.diagnoses) {
        auto made =
            substituted_list(substitution, *declared.diagnoses, named, counts);
        if (!made)
            return made.failure();
        context.set_diagnoses(used, *made);
    }
    return done;
}

/* [class.base.init]: one of the pattern's mem-initializers, substituted:
   the subobject it initializes and its initializer */
Checked
TemplateRules::initialize_subobject(Substitution &substitution, Function used,
                                    Declaration target, Expression initializer,
                                    OwnedArray<Declaration> &initialized,
                                    OwnedArray<Expression> &values)
{
    Optional<Type> base = target.as_type_alias();
    if (auto c = target.as_class())
        base = Type::of_class(*c);
    Optional<Declaration> subobject;
    if (base) {
        Restore<bool> of_class(substitution.names_class, true);
        auto made_substituted = substitution.type(*base);
        if (!made_substituted)
            return made_substituted.failure();
        Optional<Type> made = *made_substituted;
        if (!made)
            return context.ill_formed(target.where(), "class.base.init",
                                      "a constructor initializer invalid "
                                      "with the template's arguments");
        /* [class.base.init]/2 (clang's words) */
        if (!made->as_class())
            return context.ill_formed(
                target.where(), "class.base.init",
                "constructor initializer '{}' does not name a class", *made);
        Class of_base = *made->as_class();
        Class whole = *used.object_class();
        if (!ConstructorInitializerRules::initializable_class(whole, of_base))
            return context.ill_formed(
                target.where(), "class.base.init",
                "type '{}' is not a direct or virtual base of '{}'", *made,
                Declaration(whole));
        subobject = of_base;
    } else {
        subobject = *substitution.declaration(target);
    }
    /* (of a base, where it was written: the alias made for it there) */
    Location at = initializer.where();
    if (target.as_type_alias())
        at = target.where();
    if (Checked once = ConstructorInitializerRules::initialized_once(
            context, at, *subobject, initialized);
        !once)
        return once;
    Restore<Optional<Type>> constructed(substitution.subobject_type, base);
    Optional<Location> named;
    if (target.as_data_member())
        named = target.where();
    Restore<Optional<Location>> member(context.within.member_initialized,
                                       named);
    auto value = substitution.initializer(initializer);
    if (!value)
        return value.failure();
    initialized.append(*subobject);
    values.append(*value);
    return done;
}

/* [temp.variadic]/5.3: a mem-initializer, of each element of the packs it
   names when it is an expansion */
Checked TemplateRules::instantiate_initializer(
    Substitution &substitution, Function used, MemberInitializer initializer,
    OwnedArray<Declaration> &initialized, OwnedArray<Expression> &values)
{
    Declaration target = initializer.target;
    auto alias = target.as_type_alias();
    Optional<Type> pattern;
    if (alias)
        pattern = alias->as_pack_expansion();
    if (!pattern)
        return initialize_subobject(substitution, used, target,
                                    initializer.initializer, initialized,
                                    values);
    UnexpandedPacks named;
    unexpanded_packs(context, *pattern, named);
    unexpanded_packs(context, initializer.initializer, named);
    auto expanding = substitution.expansion(named);
    if (!expanding)
        return expanding.failure();
    if (expanding->state == Substitution::Expansion::State::Invalid)
        return context.ill_formed(target.where(), "temp.variadic",
                                  "pack expansion contains parameter packs "
                                  "that have different lengths");
    if (expanding->state == Substitution::Expansion::State::Kept)
        return context.not_yet(target.where(), "temp.variadic",
                               "a mem-initializer's expansion of packs of an "
                               "enclosing template");
    Declaration element =
        context.declare_type_alias(target.where(), Name(0), *pattern);
    for (uint32_t i = 0; i < expanding->count; i++) {
        if (substitution.element_expands(named, i))
            return context.not_yet(target.where(), "temp.variadic",
                                   "a mem-initializer's expansion of a pack "
                                   "expanded in part");
        Restore<Optional<uint32_t>> at(substitution.element, i);
        if (auto made = initialize_subobject(substitution, used, element,
                                             initializer.initializer,
                                             initialized, values);
            !made)
            return made.failure();
    }
    return done;
}

/* the conditions of a list, the dependent ones substituted */
Analysed<EnableIfIndex>
TemplateRules::substituted_list(Substitution &substitution, EnableIfIndex first,
                                ParameterList named,
                                const OwnedArray<uint32_t> &counts)
{
    ExpressionRules expressions(context);
    OwnedArray<EnableIf> made;
    for (Optional<EnableIfIndex> at = first; at;
         at = context.enable_if(*at).next) {
        EnableIf asked = context.enable_if(*at);
        if (asked.dependent) {
            if (asked.parameters) {
                bind_parameters(substitution, named,
                                context.scope_at(*asked.parameters), counts);
                asked.parameters = context.scope().index();
            }
            Expression written = context.expression(asked.condition);
            Restore<bool> as_written(context.nesting.condition, true);
            auto value = substitution.expression(written);
            if (!value)
                return value.failure();
            auto converted =
                expressions.contextually_converted(written.where(), *value);
            if (!converted)
                return converted.failure();
            if (!*converted)
                return expressions.not_contextually_bool(written.where(),
                                                         *value);
            asked.condition = (*converted)->index();
            asked.dependent = (*converted)->is_type_dependent() ||
                              (*converted)->is_value_dependent();
            if (asked.dependent)
                return context.not_yet(written.where(), "ext:gnu_attributes",
                                       "an enable_if condition still "
                                       "dependent");
        }
        made.append(asked);
    }
    Optional<EnableIfIndex> next;
    for (uint32_t i = made.size(); i-- > 0;) {
        made[i].next = next;
        next = context.enable_if(made[i], false);
    }
    return *next;
}

Checked TemplateRules::instantiate_body(Substitution &substitution,
                                        Function used, Function pattern)
{
    /* (a lambda-expression's body: its captures) */
    if (auto within =
            LambdaRules::instantiated_body(used, context.active_lambda())) {
        Context::LambdaBody lambda = *within;
        Restore<Optional<Context::LambdaBody &>> body(context.lambda_body,
                                                      lambda);
        lambda.constants = context.constant_names.size();
        ExpressionIndex start = context.next_expression();
        if (Checked made = substituted_body(substitution, used, pattern); !made)
            return made;
        return LambdaRules(context).constant_names_captured(lambda, start);
    }
    return substituted_body(substitution, used, pattern);
}

/* the types of the dynamic-exception-specification of `pattern`, before
   C++17 */
Checked TemplateRules::substituted_exceptions(Substitution &substitution,
                                              Function pattern,
                                              FunctionParameters &named)
{
    ParameterList written = pattern.definition_parameters();
    OwnedArray<Type> allowed;
    for (uint32_t i = 0; i < written.allowed_exception_count(); i++) {
        auto made =
            expanded(substitution, written.allowed_exception(i), allowed);
        if (!made)
            return made.failure();
        if (!*made)
            return context.ill_formed(pattern.where(), "except.spec",
                                      "an exception specification invalid "
                                      "with the template's arguments");
    }
    named.allowed_exceptions = context.listed({allowed.data(), allowed.size()});
    return done;
}

Checked TemplateRules::substituted_body(Substitution &substitution,
                                        Function used, Function pattern)
{
    /* (a comparison, too, for its class's specialization) */
    if (pattern.is_defaulted_later() &&
        ComparisonRules::is_comparison(pattern.name())) {
        if (used.is_defaulted())
            return done;
        return ComparisonRules(context, *used.object_class())
            .define_after_declaration(used, *used.object_class(), pattern);
    }
    analyse_waiting(pattern);
    Optional<Statement> body = pattern.body();
    /* (a template defined after its use: not yet, [temp.point]/7 would
       define it at the end of the translation unit) */
    if (!body)
        return done;
    /* (the body is analysed all the same, for its own errors) */
    (void)FunctionDefinitionRules::return_type_complete(context, used);
    if (Checked checked =
            FunctionDefinitionRules::signature_not_abstract(context, used);
        !checked)
        return checked;
    if (Checked room = may_nest(pattern.where()); !room)
        return room;
    Deeper deeper(context.instantiation_depth);
    InstantiationUnit written_in(
        context, pattern.body() ? pattern.body()->where() : pattern.where());
    /* [dcl.fct.def.default]/5: "defined at the point where it is explicitly
       defaulted", for these arguments */
    if (pattern.is_defaulted_later())
        return SpecialMemberRules(context).define_after_declaration(
            used, pattern.where());
    /* [temp.res]/1: the definition's names were bound where it is; the
       instantiation is in the template's scope, the parameters of the
       specialization in its function parameter scope */
    Restore<Optional<Function>> instantiated(context.body_instantiated,
                                             pattern);
    Scope around = pattern.scope();
    /* ([class.local]/1: a local class's member, in the scope of the
       specialization's function, whose block-scope declarations it finds) */
    if (auto of = used.member_of(); of && of->scope().function())
        around = used.scope();
    EnteredScope template_scope(context, around);
    ParameterList definition = pattern.definition_parameters();
    OwnedArray<uint32_t> counts;
    if (Checked counted = substitution.parameter_counts(
            definition, used.declared_parameters().count, counts);
        !counted)
        return counted;
    FunctionParameters named = named_parameters(used, definition, counts);
    if (Checked allowed = substituted_exceptions(substitution, pattern, named);
        !allowed)
        return allowed;
    FunctionScope scope(context, used.return_type(), used.parameters(), used,
                        context.parameter_list(named));
    Scope parameter_scope = context.scope();
    bind_parameters(substitution, definition, *pattern.parameter_scope(),
                    counts);
    /* [class.base.init]: a constructor's mem-initializers, each
       substituted, of the specialization's bases and members (and each's
       errors its own, the body analysed after them) */
    Failures failed;
    if (used.is_constructor()) {
        /* (owned: looked at below by work that uses the scratch) */
        OwnedArray<Declaration> initialized;
        OwnedArray<Expression> substituted_values;
        for (MemberInitializer initializer : pattern.initializers()) {
            if (auto done_ =
                    instantiate_initializer(substitution, used, initializer,
                                            initialized, substituted_values);
                !done_)
                failed.add(done_.failure());
        }
        if (Checked checked =
                ConstantExpressionRules(context).check_invocations(used);
            !checked)
            failed.add(checked.failure());
        ScratchFrame<Expression> values(context.scratch);
        for (Expression value : substituted_values)
            values.append(value);
        /* (a failed one leaves its subobject's initialization unknown) */
        if (!failed) {
            CheckedSpan<const Declaration> with_values(initialized.data(),
                                                       initialized.size());
            if (!initialized.empty())
                used.set_member_initializers(context, with_values,
                                             values.span());
            /* /9: the other subobjects, default-initialized (a delegating
               constructor's by its target) */
            Class of = *used.object_class();
            bool delegates =
                initialized.size() == 1 && initialized[0] == Declaration(of);
            SpecialMemberRules special(context);
            Optional<UninitializedSubobject> missing;
            if (!delegates)
                missing =
                    special.uninitialized_subobject(of, with_values, false);
            if (missing)
                return special.must_initialize(used.where(), of, *missing);
            if (!delegates)
                if (Checked called =
                        InitializationRules(context)
                            .default_initialize_subobjects(
                                of, with_values, used.where(),
                                InitializationRules::SubobjectsOf::Written,
                                used);
                    !called)
                    return called;
            /* (their default member initializers are instantiated now) */
            if (!delegates)
                if (Checked outlived =
                        InitializationRules(context).subobjects_outlive(
                            of, with_values, values.span(), used.where());
                    !outlived)
                    failed.add(outlived.failure());
            if (Checked bound = SourceLocationRules(context).bind_constructor(
                    used, used.where());
                !bound)
                return bound;
        }
    }
    if (Checked checked =
            ConstantExpressionRules(context).check_invocations(used);
        !checked)
        failed.add(checked.failure());
    auto made = substitution.statement(*body);
    failed.add(made);
    failed.add(CoroutineRules::finish(context, used, !failed));
    if (failed)
        return failed.failed();
    /* [dcl.fct.def.general]/2: the definition's parameter types are
       complete (lowering asks how they are passed) */
    for (Parameter parameter : used.parameters())
        if (Checked completed = complete(parameter.type); !completed)
            return completed;
    /* (its parameters as the definition names them, the variables of
       `parameter_scope`, which lowering reads by name) */
    SpecialMemberRules(context).prepare_calls(used);
    if (Checked checked =
            SpecialMemberRules(context).parameters_destroyed(used);
        !checked)
        return checked;
    if (used.name().is_destructor())
        if (Checked chosen = AllocationRules(context).destructor_deallocation(
                *used.object_class(), used.where());
            !chosen)
            return chosen;
    if (Checked checked = LocalClassRules(context).definition(used, *made);
        !checked)
        return checked.failure();
    used.define(context, *made, named, parameter_scope);
    ThreadSafetyRules(context).body(used);
    return PlaceholderRules(context).finish_return_deduction(used);
}

bool TemplateRules::enclose(Template of, Substitution &substitution)
{
    Optional<Declaration> owner = of.scope().owner();
    if (owner && owner->as_class())
        return enclose(*owner->as_class(), substitution);
    /* [temp.friend]: a class template specialization's friend template */
    auto pattern = of.pattern();
    if (!pattern || !pattern->as_function())
        return false;
    auto befriending = pattern->as_function()->friend_of_instance();
    return befriending && enclose(*befriending, substitution);
}

/* [class.local]: `made`, a class of the body of an instantiation: that
   function's arguments, and the classes its body has made */
bool TemplateRules::enclose_local(Class made, Substitution &substitution)
{
    auto function = made.scope().function();
    if (!function)
        return false;
    if (auto specialization = function->specialization()) {
        Template of = specialization->of();
        substitution.enclosing(of.depth(), *specialization);
        (void)enclose(of, substitution);
    } else {
        auto of = function->class_of_instance();
        if (!of || !enclose(*of, substitution))
            return false;
    }
    for (Context::BlockType at : context.block_types(function)) {
        Class other = made;
        if (auto c = context.declaration(at.type).as_class())
            other = *c;
        auto from = other.instantiated_from();
        if (from)
            substitution.current_instantiation(*from->as_class(), other);
    }
    return true;
}

/* [temp.inst]: a class the pattern's body declares, made where the
   instantiation first names it, its members' definitions with it: no other
   place can (their names are those of this body) */
Analysed<Class> TemplateRules::local_class(Substitution &substitution,
                                           Class pattern)
{
    DefinitionApart apart(context);
    Scope block = context.scope().namespace_or_block();
    if (!block.is_block())
        return context.not_yet(pattern.where(), "class.local",
                               "a local class of a template named outside its "
                               "function");
    EnteredScope in(context, block);
    Class made =
        context.declare_class(pattern.where(), pattern.name(), pattern.key());
    context.instantiated_from(made, pattern);
    SymbolAttributes asked;
    asked.inherit_symbols(pattern.symbol_attributes());
    made.add_symbol_attributes(context, asked);
    substitution.rename(pattern, made);
    if (!pattern.is_defined())
        return made;
    if (Checked defined = defined_from(substitution, pattern, made); !defined)
        return defined.failure();
    if (Checked defined = define_local_members(substitution, made); !defined)
        return defined.failure();
    return made;
}

Checked TemplateRules::local_enumeration(Substitution &substitution,
                                         Enumeration pattern)
{
    DefinitionApart apart(context);
    Scope block = context.scope().namespace_or_block();
    if (!block.is_block())
        return context.not_yet(
            pattern.where(), "class.local",
            "a local enumeration of a template named outside "
            "its function");
    EnteredScope in(context, block);
    EnumeratorRules enumerators(context);
    auto head = enumerators.instantiated_head(substitution, pattern);
    if (!head)
        return head.failure();
    Enumeration made = *head;
    substitution.rename(pattern, made);
    if (!pattern.is_defined())
        return done;
    return enumerators.instantiated_enumerators(substitution, made, pattern);
}

Checked TemplateRules::defined_from(Substitution &substitution, Class pattern,
                                    Class made)
{
    substitution.current_instantiation(pattern, made);
    Specializations published(context);
    published.instantiation(made, Instantiation::Defining);
    made.instantiate_from(context, pattern, none_value);
    if (Checked checked = instantiate_class(substitution, pattern, made);
        !checked) {
        Instantiation state = Instantiation::Unsupported;
        if (checked.failure().why == Failure::Diagnosed)
            state = Instantiation::Diagnosed;
        published.instantiation(made, state);
        return checked.failure();
    }
    published.instantiation(made, Instantiation::Defined);
    return done;
}

/* (every member's errors are reported) */
Checked TemplateRules::define_local_members(Substitution &substitution,
                                            Class made)
{
    Failures failed;
    for (Declaration member : made.members())
        failed.add(define_local_member(substitution, member));
    if (failed)
        return failed.failed();
    return done;
}

Checked TemplateRules::define_local_member(Substitution &substitution,
                                           Declaration member)
{
    Specializations published(context);
    if (auto nested = member.as_class();
        nested && nested->instantiated_from()) {
        if (Checked completed = complete(*nested); !completed)
            return completed;
        if (Checked defined = define_local_members(substitution, *nested);
            !defined)
            return defined;
        return done;
    }
    /* (now: it may name what the body declares) */
    if (auto data = member.as_data_member();
        data && data->initializer_instantiation() == Instantiation::Used) {
        if (Checked made_ = member_initializer(substitution, *data); !made_)
            return made_;
        return done;
    }
    auto function = member.as_function();
    auto from = member.instantiated_from();
    /* (each default argument's errors are its own) */
    Failures failed;
    /* [impl.clang]: its default arguments and exception specification
       with it, not once they are needed ([temp.inst]/4, /14) */
    if (function && from && !function->is_deleted()) {
        Restore<bool> immediate(context.nesting.immediate,
                                function->constexpr_kind() ==
                                    ConstexprKind::Consteval);
        uint32_t i = 0;
        for (Parameter parameter : function->parameters()) {
            uint32_t at = i++;
            if (!parameter.default_argument)
                continue;
            DefinitionApart apart(context);
            /* (in its class, not in the function around that) */
            EnteredScope written_in(context, function->member_of()->members());
            OutsideFunction outside(context);
            ClosureIndex closures = context.next_closure();
            auto value = substitution.initializer(*parameter.default_argument);
            context.closures_written_in(closures, *function,
                                        function->parameters().size() - at);
            if (!value) {
                failed.add(value.failure());
                continue;
            }
            context.set_default_argument(*function, at, *value);
        }
        if (failed)
            return failed.failed();
        /* (the template's own, if ill-formed, was reported) */
        if (from->as_function()->parameters().exception_state() !=
            ExceptionState::Diagnosed)
            if (Checked known = exception_needed(*function); !known)
                return known;
    }
    /* (one that an earlier member's body used, too: here, not later, where
       the names of the function around are not known) */
    if (!function || !from || function->is_deleted() || function->body() ||
        (function->instantiation() != Instantiation::NotBegun &&
         function->instantiation() != Instantiation::Used))
        return done;
    Function pattern = *from->as_function();
    if (!pattern.body())
        return done;
    if (Checked known = exception_needed(*function); !known)
        return known;
    published.instantiation(*function, Instantiation::Defining);
    Checked defined = instantiate_body(substitution, *function, pattern);
    if (!defined) {
        Instantiation state = Instantiation::Unsupported;
        if (defined.failure().why == Failure::Diagnosed)
            state = Instantiation::Diagnosed;
        published.instantiation(*function, state);
        return defined;
    }
    published.instantiation(*function, Instantiation::Defined);
    return done;
}

bool TemplateRules::enclose(Class made, Substitution &substitution)
{
    if (made.is_closure())
        return enclose(*made.closure(), substitution);
    bool any = false;
    for (Optional<Class> c = made; c;) {
        if (auto pattern = c->instantiation_pattern()) {
            substitution.current_instantiation(*pattern, *c);
            if (auto of = c->specialization())
                substitution.enclosing(of->of().depth(),
                                       c->instantiation_arguments());
            any = true;
        }
        /* [class.local]: a class of an instantiation's body */
        if (c->scope().is_block() && c->instantiated_from())
            any = enclose_local(*c, substitution) || any;
        Optional<Declaration> owner = c->scope().owner();
        c = none_value;
        if (owner)
            c = owner->as_class();
    }
    return any;
}

Template TemplateRules::origin(Template of)
{
    return of.origin();
}

Analysed<Optional<TemplateArgument>>
TemplateRules::argument_found(Template of, uint32_t i, const Deduced &deduced,
                              CheckedSpan<const TemplateArgument> earlier)
{
    if (deduced.found)
        return Optional<TemplateArgument>(deduced.argument);
    /* [temp.arg.explicit]/3 */
    if (of.parameter(i).pack)
        return Optional<TemplateArgument>(Specializations(context).pack({}));
    if (of.parameter(i).default_refused)
        return Optional<TemplateArgument>();
    /* [temp.deduct]/8: invalid with the arguments before it, a failure of
       the deduction */
    Diagnostics::Trap trap(context);
    /* [class.access]/1: checked as the template's declaration does */
    EnteredScope declared_in(context, of.scope());
    auto given = default_argument(of, i, earlier);
    if (given || given.failure().why != Failure::Diagnosed || !trap.sprung())
        return given;
    trap.answered();
    return Optional<TemplateArgument>();
}

Analysed<Optional<TemplateArgument>>
TemplateRules::default_argument(Template of, uint32_t i,
                                CheckedSpan<const TemplateArgument> earlier)
{
    TemplateParameter parameter = of.parameter(i);
    if (!parameter.default_argument)
        return Optional<TemplateArgument>();
    if (parameter.default_refused)
        return context.refused_quietly();
    context.uses_default(parameter);
    /* [temp.deduct]/8: "Access checking is done as part of the substitution
       process", also in a declaration whose own names' access waits
       ([class.access]/6) */
    ImmediateAccess immediate(context);
    /* [temp.deduct]/8: what the aliases written in it require of their
       arguments comes before what they stand for, which an invalid one of
       may not be formed */
    auto required = default_obligations_hold(of, i, earlier);
    if (!required)
        return required.failure();
    if (!*required)
        return context.ill_formed(*parameter.default_argument, "temp.arg",
                                  "a default template argument invalid "
                                  "with the template's arguments");
    Substitution substitution(context, of.where(), of.depth(), earlier);
    (void)enclose(of, substitution);
    if (parameter.kind == TemplateParameterKind::Type) {
        ClosureIndex closures = context.next_closure();
        auto type_substituted =
            substitution.type(context.bound_type(parameter.default_type));
        if (!type_substituted)
            return type_substituted.failure();
        context.closures_as_their_patterns(closures);
        Optional<Type> type = *type_substituted;
        if (!type)
            return context.ill_formed(*parameter.default_argument, "temp.arg",
                                      "a default template argument invalid "
                                      "with the template's arguments");
        return Optional<TemplateArgument>(TemplateArgument::of_type(*type));
    }
    if (parameter.kind == TemplateParameterKind::Template) {
        TemplateArgument written;
        if (parameter.default_template)
            written =
                TemplateArgument::of_template(*parameter.default_template);
        else
            written = TemplateArgument::of_dependent_template(
                context.bound_type(parameter.default_type));
        auto named = substitution.substituted_argument(
            written, ArgumentMatching::Matched);
        if (!named)
            return named.failure();
        if (!*named)
            return context.ill_formed(*parameter.default_argument, "temp.arg",
                                      "a default template argument invalid "
                                      "with the template's arguments");
        return *named;
    }
    if (parameter.kind != TemplateParameterKind::NonType ||
        !parameter.default_value)
        return context.not_yet(*parameter.default_argument, "temp.arg",
                               "this default template-argument");
    auto type_substituted =
        substitution.type(context.bound_type(parameter.type));
    if (!type_substituted)
        return type_substituted.failure();
    Optional<Type> type = *type_substituted;
    ClosureIndex closures = context.next_closure();
    auto value =
        substitution.expression(context.expression(*parameter.default_value));
    if (!value)
        return value.failure();
    /* [impl.clang]: the closure types of a member template's are its
       class's */
    if (auto owner = of.scope().owner(); owner && owner->as_class())
        context.closures_written_in(closures, *owner, 0);
    if (!type)
        return context.ill_formed(*parameter.default_argument, "temp.arg",
                                  "a default template argument invalid "
                                  "with the template's arguments");
    /* [temp.param]/6 */
    if (Checked allowed = structural(*type, *parameter.default_argument);
        !allowed)
        return allowed.failure();
    auto converted =
        non_type_argument(*type, *value, *parameter.default_argument);
    if (!converted)
        return converted.failure();
    return Optional<TemplateArgument>(*converted);
}

Type TemplateRules::dependent_class(
    Template of, CheckedSpan<const TemplateArgument> arguments)
{
    /* [temp.dep.type]/1: "in the definition of a primary class template
       ..., the name of the class template followed by the template
       argument list of the primary template ... enclosed in <>" names
       the current instantiation */
    bool own = own_arguments(of.depth(), of.parameter_count(), arguments);
    /* (the parameters by position: the name is used within the
       template's definition, the region of its class) */
    Optional<Declaration> pattern = of.pattern();
    if (own && pattern && pattern->as_class() && defined_within(*pattern))
        return Type::of_class(*pattern->as_class());
    Type written = Specializations(context).written(of, arguments);
    /* ... "in the definition of a partial specialization ..., the name of
       the class template followed by the template argument list of the
       partial specialization enclosed in <>" */
    for (Optional<Template> partial = origin(of).first_partial(); partial;
         partial = partial->next_partial()) {
        pattern = partial->pattern();
        if (pattern && pattern->as_class() && defined_within(*pattern) &&
            equivalent(*partial->partial_of(), written) == Equivalence::Same)
            return Type::of_class(*pattern->as_class());
    }
    return written;
}

/* whether analysis is within the class `pattern`'s definition, or
   ([temp.mem.func]/1) that of a member of it outside it, the type before
   the declarator-id too */
bool TemplateRules::defined_within(Declaration pattern)
{
    for (Optional<Declaration> c = context.nesting.member_defined; c;) {
        if (*c == pattern)
            return true;
        Scope around = c->scope();
        if (around.is_template_parameters())
            around = *around.enclosing();
        c = around.owner();
    }
    for (Optional<Scope> region = context.scope(); region;
         region = region->enclosing())
        if (region->owner() == pattern)
            return true;
    return false;
}

Analysed<Class> TemplateRules::class_specialization(
    Template of, CheckedSpan<const TemplateArgument> arguments, Location at)
{
    HackShare hack_share(8);
    Specializations published(context);
    if (auto made = published.find(of, arguments)) {
        Class c = *made->declaration().as_class();
        /* (failed before, and reported then) */
        if (c.instantiation() == Instantiation::Diagnosed)
            return Failed{Failure::Diagnosed};
        if (c.instantiation() == Instantiation::Unsupported)
            return Failed{Failure::Unsupported};
        return c;
    }
    /* (a constrained template's arguments kept apart from the caller's
       scratch frame: the evaluation may grow it, and they are published
       after) */
    OwnedArray<TemplateArgument> stable;
    if (origin(of).constraint()) {
        for (TemplateArgument argument : arguments)
            stable.append(argument);
        arguments = {stable.data(), stable.size()};
    }
    if (Checked checked = constraints_hold(of, arguments, at); !checked)
        return checked.failure();
    /* (its class-key a definition's, the primary's, else a partial
       specialization's, else a declaration's) */
    Optional<Declaration> declared = of.pattern();
    for (Optional<Template> partial = origin(of).first_partial();
         partial && (!declared || !declared->as_class());
         partial = partial->next_partial())
        declared = partial->pattern();
    /* (a template only declared: an incomplete type) */
    Name name = of.name();
    ClassKey key = of.declared_key();
    if (declared && declared->as_class()) {
        name = declared->as_class()->name();
        key = declared->as_class()->key();
    }
    /* [temp.spec]/4: the specialization is a class of the template's
       scope that no lookup finds by its name (the template is found);
       [temp.inst]/2: declared alone, defined where a complete type is
       needed (complete) */
    Class made =
        context.declare_hidden_class(of.scope(), of.where(), name, key);
    published.add(of, arguments, made);
    return made;
}

Checked TemplateRules::complete(Type type)
{
    auto c = type.element_type().as_class();
    if (!c)
        return done;
    return complete(*c);
}

/* [temp.inst]/2: "the class template specialization is implicitly
   instantiated when the specialization is referenced in a context that
   requires a completely-defined object type or when the completeness of
   the class type affects the semantics of the program" */
Checked TemplateRules::complete(Class c)
{
    if (hack_sema && c.hack_whole())
        return hack_complete(c);
    HackShare hack_share(1);
    return hack_complete(c);
}

Checked TemplateRules::hack_complete(Class c)
{
    Optional<Specialization> specialization = c.specialization();
    /* ([temp.inst]/3: or a member class of one) */
    Optional<Class> member_pattern = c.instantiation_pattern();
    if ((!specialization && !member_pattern) ||
        c.explicitly() == Explicitly::Specialized)
        return done;
    Instantiation before = c.instantiation();
    /* (one that found no definition is kept by nothing: asked again) */
    if (context.watch() && before != Instantiation::NotBegun &&
        before != Instantiation::Used)
        (*context.watch()).uses_answer(Declaration(c).index().hashed());
    switch (before) {
    case Instantiation::Defining:
    case Instantiation::Defined:
        return done;
    case Instantiation::Diagnosed:
        return Failed{Failure::Diagnosed};
    case Instantiation::Unsupported:
        return Failed{Failure::Unsupported};
    case Instantiation::NotBegun:
    case Instantiation::Used:
        break;
    }
    KeptAnswer answer(context);
    Optional<Class> pattern = member_pattern;
    Optional<Specialization> with;
    if (specialization) {
        Template of = specialization->of();
        /* [temp.class.spec.match]/1: from a partial specialization that
           matches, with its deduced arguments, or from the primary */
        /* (incomplete to what matching the partial specializations asks) */
        Specializations matching(context);
        matching.instantiation(c, Instantiation::Defining);
        OwnedArray<TemplateArgument> deduced;
        OwnedArray<TemplateArgument> given;
        for (TemplateArgument argument : specialization->arguments())
            given.append(argument);
        auto partial = instantiated_from(of, {given.data(), given.size()},
                                         c.where(), deduced);
        matching.instantiation(c, Instantiation::NotBegun);
        if (!partial && partial.failure().why == Failure::Diagnosed) {
            matching.instantiation(c, Instantiation::Diagnosed);
            answer.is(c);
            context.note(needed_at.value_or(c.where()),
                         "in instantiation of template class '{}' requested "
                         "here",
                         Type::of_class(c));
        }
        if (!partial)
            return partial.failure();
        Template from = of;
        if (*partial) {
            from = **partial;
            with = context.elements(Specializations(context).pack(
                CheckedSpan<const TemplateArgument>(deduced.data(),
                                                    deduced.size())));
        }
        Optional<Declaration> defined = from.pattern();
        /* [temp.mem]/1, [temp.point]/4: a member class template that is
           defined outside its class after the class's instantiation */
        while (!defined ||
               !Type::of_class(*defined->as_class()).is_complete()) {
            auto member = Declaration(from).instantiated_from();
            if (!member || !member->as_template())
                break;
            from = *member->as_template();
            defined = from.pattern();
        }
        pattern = none_value;
        if (defined)
            pattern = defined->as_class();
    }
    /* (of a template not defined yet, an incomplete type: the use that
       needs it complete says so) */
    bool complete = pattern && Type::of_class(*pattern).is_complete();
    /* (one whose definition failed was reported) */
    if (pattern && !complete &&
        context.refused(pattern->scope(), pattern->name()))
        return context.refused_quietly();
    if (!complete)
        return done;
    Diagnostics::Reported outside_immediate_context(context);
    /* (its members' names are no part of the operand or declaration that
       needs it) */
    ImmediateAccess immediate(context);
    LinkageSpecified linkage(context, false, false);
    DefinitionApart apart(context);
    Specializations published(context);
    published.instantiation(c, Instantiation::Defining);
    answer.is(c);
    Class(c).instantiate_from(context, *pattern, with);
    Substitution substitution(context, pattern->where());
    (void)enclose(c, substitution);
    uint32_t errors = context.errors();
    if (Checked checked = instantiate_class(substitution, *pattern, c);
        !checked) {
        if (needed_at && !context.is_trapping() && context.errors() != errors)
            context.note(*needed_at,
                         "in instantiation of template class '{}' requested "
                         "here",
                         Type::of_class(c));
        Instantiation state = Instantiation::Unsupported;
        if (checked.failure().why == Failure::Diagnosed)
            state = Instantiation::Diagnosed;
        published.instantiation(c, state);
        return checked.failure();
    }
    published.instantiation(c, Instantiation::Defined);
    if (c.explicitly() == Explicitly::InstantiatedElsewhere)
        for (Declaration member : c.members())
            published.instantiated_elsewhere(member);
    /* ([impl.clang]: what asked for it says no more; a later use finds the
       class complete without what it lost) */
    if (c.has_lost_members())
        return Failed{Failure::Diagnosed};
    return done;
}

/* [temp.friend]/9: the friend of `made`, a constrained one, that
   `function`, of `parameters` with the class's arguments, declares again */
Optional<Function>
TemplateRules::constrained_friend(Class made, Function function,
                                  FunctionParameters parameters)
{
    Optional<Function> found;
    for (Optional<FriendIndex> next = made.first_friend(); next;) {
        auto f = context.next_friend(next).as_function();
        if (!f || f->name() != function.name() ||
            f->scope() != function.scope() ||
            !(f->parameters() == context.parameter_list(parameters)))
            continue;
        auto from = f->instantiated_from();
        if (from && equivalent(from->as_function()->trailing_requires_clause(),
                               function.trailing_requires_clause()) ==
                        Equivalence::Same)
            found = f;
    }
    return found;
}

/* [temp.param]/14, of the friend declarations of `t` in `pattern` */
static Checked friend_defaults_in_order(Context &context, Class pattern,
                                        Template t)
{
    Checked checked = done;
    for (Context::FriendDefaults &d : context.friend_defaults) {
        if (d.befriending.index() != pattern.index() ||
            d.declared.index() != t.index())
            continue;
        if (d.declared_before)
            checked = context.ill_formed(d.missing, "temp.param",
                                         "a template parameter missing a "
                                         "default argument after one that has "
                                         "one");
        d.declared_before = true;
    }
    return checked;
}

/* [temp.inst]/3: "for the purpose of determining whether an instantiated
   redeclaration is valid according to [basic.def.odr] and [class.mem], a
   declaration that corresponds to a definition in the template is considered to
   be a definition." */
bool TemplateRules::defined_by_friend(Function function)
{
    auto from = function.instantiated_from();
    return from && function.friend_of_instance() && from->is_defined();
}

/* [temp.inst]/3: the friends' declarations are instantiated with the
   class: one declared elsewhere is befriended as it is; one a definition
   here first declared (hidden) is made with the class's arguments, its
   body where it is used */
Checked TemplateRules::instantiate_friends(Substitution &substitution,
                                           Class pattern, Class made,
                                           Friends which)
{
    Restore<bool> empty(substitution.empty_arrays, true);
    /* (each friend's errors are its own) */
    Failures failed;
    /* (the last one written is the first of the list) */
    OwnedArray<Declaration> written;
    for (Optional<FriendIndex> f = pattern.first_friend(); f;)
        written.append(context.next_friend(f));
    for (Declaration friend_ : std::views::reverse(written)) {
        auto t = friend_.as_template();
        /* (one of a non-template class around it is what it is) */
        bool made_template = t && t->pattern() &&
                             t->templated() == DeclarationKind::Function &&
                             t->depth() != 0;
        if (t && which == Friends::DeclaredHere)
            failed.add(friend_defaults_in_order(context, pattern, *t));
        if (t && which == Friends::DeclaredHere)
            for (const Context::FriendConstraints &one :
                 context.friend_constraints)
                if (one.befriending == pattern && one.declared == *t)
                    failed.add(TemplateDeclarationRules::constraints_differ(
                        context, *t, one.differ));
        auto function = friend_.as_function();
        bool declared_here =
            made_template ||
            (function && friend_.is_hidden() && !function->specialization());
        if (declared_here != (which == Friends::DeclaredHere))
            continue;
        if (made_template) {
            failed.add(instantiate_friend_template(substitution, *t, made));
            continue;
        }
        if (!declared_here) {
            /* (a class around it, or a member of one: the
               specialization's) */
            Optional<Declaration> meant;
            if (friend_.as_class())
                meant = substitution.instance_of(friend_);
            if (!meant)
                meant = substitution.declaration(friend_);
            context.befriend(made, meant.value_or(friend_));
            continue;
        }
        auto returns_substituted =
            substitution.type(function->declared_return_type());
        if (!returns_substituted) {
            failed.add(returns_substituted.failure());
            continue;
        }
        Optional<Type> returns = *returns_substituted;
        auto substituted = substitution.parameters(*function);
        if (!substituted) {
            failed.add(substituted.failure());
            continue;
        }
        Optional<FunctionParameters> parameters = *substituted;
        if (!returns || !parameters) {
            failed.add(invalid_type(context, pattern.where(), "temp.inst",
                                    "a friend's type invalid with the "
                                    "template's arguments"));
            continue;
        }
        /* [temp.friend]/9: a constrained one is its class's alone */
        Optional<Function> earlier;
        if (!function->trailing_requires_clause())
            earlier =
                context.hidden_friend(function->scope(), function->name(),
                                      context.parameter_list(*parameters));
        /* [namespace.memdef]/3: one the namespace has declared before is
           declared again */
        if (!earlier && !function->trailing_requires_clause()) {
            ParameterList list = context.parameter_list(*parameters);
            for (Declaration d :
                 context.declared_in(function->scope(), function->name()))
                if (auto visible = d.as_function();
                    visible && !visible->specialization() &&
                    visible->parameters() == list)
                    earlier = visible;
        }
        if (earlier && !function->is_defined() &&
            earlier->declared_return_type() == *returns) {
            context.befriend(made, *earlier);
            continue;
        }
        if (function->trailing_requires_clause())
            earlier = constrained_friend(made, *function, *parameters);
        /* [basic.def.odr]/1 */
        bool defined = false;
        if (earlier)
            defined = earlier->is_defined() || defined_by_friend(*earlier);
        if (defined && function->is_defined()) {
            failed.add(context.ill_formed(function->where(), "basic.def.odr",
                                          "redefinition of '{}'",
                                          function->name()));
            context.note(Declaration(*earlier).where(),
                         "previous definition is here");
            continue;
        }
        if (earlier && !(earlier->declared_return_type() == *returns)) {
            failed.add(context.not_yet(pattern.where(), "temp.friend",
                                       "a friend function two specializations "
                                       "define or declare differently"));
            continue;
        }
        /* (its definition is this friend's from here on) */
        if (earlier) {
            Function defined_here = *earlier;
            defined_here.mark_inline(context);
            defined_here.mark_friend_of_instance(context, made);
            if (function->is_deleted())
                defined_here.mark_deleted(context, function->deleted_message());
            context.instantiated_from(defined_here, *function);
            context.befriend(made, defined_here);
            /* ([temp.inst]/4: one used before the class was instantiated
               has its definition instantiated all the same) */
            for (Context::UndefinedUse use : context.undefined_uses)
                if (use.entity == defined_here.index()) {
                    Specializations(context).instantiation(defined_here,
                                                           Instantiation::Used);
                    context.used_instantiations.append(
                        {.function = use.entity,
                         .depth = context.instantiation_depth,
                         .at = use.at,
                         .within = context.defining_use});
                }
            continue;
        }
        Function declared = context.declare_hidden_function(
            function->scope(), function->where(), function->name(), *returns,
            *parameters, function->constexpr_kind());
        declared.mark_inline(context);
        /* [dcl.fct.def.delete]/1 */
        if (function->is_deleted())
            declared.mark_deleted(context, function->deleted_message());
        if (function->is_defaulted())
            (void)ComparisonRules(context, made).declared(declared, made);
        declared.mark_friend_of_instance(context, made);
        context.instantiated_from(declared, *function);
        context.befriend(made, declared);
    }
    if (failed)
        return failed.failed();
    return done;
}

/* [class.derived]/2: the class of the base-specifier of `pattern`, or of
   each element of a pack expansion's ([temp.variadic]/5.2), complete */
/* the types of `pattern`, one, or those a pack expansion instantiates to
   ([temp.variadic]/8); false: invalid with the arguments */
Analysed<bool> TemplateRules::expanded(Substitution &substitution, Type pattern,
                                       OwnedArray<Type> &types)
{
    auto repeated = pattern.as_pack_expansion();
    if (!repeated) {
        auto one = substitution.type(pattern);
        if (!one)
            return one.failure();
        if (*one)
            types.append(**one);
        return one->has_value();
    }
    ScratchFrame<TemplateArgument> made(context.scratch);
    TemplateArgument written = TemplateArgument::of_type(*repeated);
    written.expansion = true;
    auto valid = substitution.expand(written, made, ArgumentMatching::Matched);
    if (!valid || !*valid)
        return valid;
    for (TemplateArgument one : made) {
        Type type = context.bound_type(one.type);
        if (one.expansion)
            type = context.pack_expansion(type);
        types.append(type);
    }
    return true;
}

/* HACK: the class integral_constant<bool, V> that c is or derives from */
static Optional<Class> hack_constant(Context &context, Class c, bool &value)
{
    static Name integral{0};
    if (integral == Name{0})
        integral = context.name_of("integral_constant");
    static Name member{0};
    if (member == Name{0})
        member = context.name_of("value");
    for (int i = 0; i < 12; i++) {
        if (!c.is_defined())
            return none_value;
        if (Declaration(c).name() == integral) {
            auto s = c.specialization();
            if (!s || s->argument_count() != 2)
                return none_value;
            TemplateArgument v = s->argument(1);
            if (v.kind != TemplateArgumentKind::Value)
                return none_value;
            value = v.kept() != 0;
            return c;
        }
        if (c.members().find(member))
            return none_value;
        BaseList bases = c.bases();
        auto at = bases.begin();
        if (!(at != bases.end()))
            return none_value;
        Class next = (*at).base;
        ++at;
        if (at != bases.end())
            return none_value;
        c = next;
    }
    return none_value;
}

static bool hack_in_std(Declaration d)
{
    auto owner = d.scope().owner();
    if (!owner && d.scope().enclosing())
        owner = d.scope().enclosing()->owner();
    auto n = owner ? owner->as_namespace() : none_value;
    return n && n->is_std();
}

static Optional<Class> hack_true;
/* HACK: std::__and_<B...> and std::__or_<B...>, their base known without
   overload resolution */
Optional<Class> TemplateRules::hack_junction(Class made, Location where)
{
    static Name and_{0};
    if (and_ == Name{0})
        and_ = context.name_of("__and_");
    static Name or_{0};
    if (or_ == Name{0})
        or_ = context.name_of("__or_");
    const Name name = Declaration(made).name();
    static Name implicitly{0};
    if (implicitly == Name{0})
        implicitly = context.name_of("__is_implicitly_default_constructible_safe");
    if (name == implicitly && hack_true) {
        auto s = made.specialization();
        if (!s || s->argument(0).kind != TemplateArgumentKind::Type)
            return none_value;
        Type t = context.bound_type(s->argument(0).type);
        if (t.is_dependent() || t.as_reference())
            return none_value;
        if (auto c = t.as_class()) {
            if (!c->is_defined() || c->has_several_default_constructors())
                return none_value;
            auto f = c->default_constructor();
            if (!f || f->is_explicit() || f->is_deleted() ||
                Declaration(*f).member_access() != MemberAccess::Public)
                return none_value;
            return hack_true;
        }
        if (t.is_scalar())
            return hack_true;
        return none_value;
    }
    if (!(name == and_) && !(name == or_))
        return none_value;
    auto s = made.specialization();
    if (!s)
        return none_value;
    Specialization of = *s;
    if (of.argument_count() == 1 &&
        of.argument(0).kind == TemplateArgumentKind::Pack)
        of = context.specialization(of.argument(0).pack());
    const bool stops = name == or_;
    Optional<Class> last;
    for (uint32_t i = 0; i < of.argument_count(); i++) {
        TemplateArgument a = of.argument(i);
        if (a.kind != TemplateArgumentKind::Type || a.expansion)
            return none_value;
        Type t = context.bound_type(a.type);
        auto c = t.as_class();
        if (!c || Declaration(*c).is_pattern())
            return none_value;
        if (!complete(t, where))
            return none_value;
        bool value = false;
        last = hack_constant(context, *c, value);
        if (!last)
            return none_value;
        if (value)
            hack_true = last;
        if (value == stops)
            return last;
    }
    return last;
}

Checked TemplateRules::instantiate_base(Substitution &substitution, Class made,
                                        Type pattern, Location where,
                                        OwnedArray<Class> &bases)
{
    if (auto known = hack_junction(made, where)) {
        bases.append(*known);
        return done;
    }
    OwnedArray<Type> types;
    auto valid = expanded(substitution, pattern, types);
    if (!valid)
        return valid.failure();
    if (!*valid && context.invalidity.cause == Invalidity::Cause::Unknown)
        if (Checked told = substitution.arguments_valid(pattern); !told)
            return told;
    if (!*valid)
        return invalid_type(context, where, "class.derived",
                            "a base class invalid with the template's "
                            "arguments");
    Failures failed;
    for (Type type : types) {
        auto base = type.as_class();
        if (!base) {
            failed.add(context.ill_formed(where, "class.derived",
                                          "base specifier must name a class"));
            continue;
        }
        Optional<Location> asked = needed_at;
        Checked complete_base = complete(type, where);
        needed_at = asked;
        /* ([impl.clang]: a class whose instantiation fails is no base of the
           one that asked, whose members are instantiated all the same) */
        if (!complete_base && !context.is_trapping() &&
            complete_base.failure().why == Failure::Diagnosed) {
            context.lose_member(made);
            continue;
        }
        if (!complete_base) {
            failed.add(complete_base.failure());
            continue;
        }
        if (is_undefined_specialization(*base)) {
            failed.add(incomplete_variable_type(context, where, type));
            continue;
        }
        if (!base->is_defined()) {
            failed.add(context.ill_formed(where, "class.derived",
                                          "base class has incomplete type"));
            continue;
        }
        bool repeated = false;
        for (Class earlier : bases)
            repeated = repeated || Declaration(earlier) == Declaration(*base);
        if (repeated) {
            failed.add(context.ill_formed(where, "class.mi",
                                          "base class '{}' specified more "
                                          "than once as a direct base class",
                                          Declaration(*base)));
            continue;
        }
        bases.append(*base);
        /* ([impl.clang]: nor is one derived from such a class valid) */
        if (base->has_lost_members())
            context.lose_member(made);
    }
    if (failed)
        return failed.failed();
    return done;
}

/* [class.dtor]/4: "At the end of the definition of a class, overload
   resolution is performed among the prospective destructors declared in that
   class with an empty argument list to select the destructor for the class
   ... The program is ill-formed if overload resolution fails." */
Checked TemplateRules::destructor_selected(Substitution &substitution,
                                           Class pattern, Class made,
                                           Location at)
{
    /* (each part's errors are its own) */
    Failures failed;
    uint32_t selected = 0;
    LookupResult prospective =
        context.lookup_in(pattern.members(), pattern.destructor()->name());
    bool constrained = false;
    for (Declaration d : prospective)
        constrained =
            constrained || d.as_function()->trailing_requires_clause();
    if (!constrained)
        return done;
    for (Declaration d : prospective) {
        auto eligible = eligible_member(substitution, *d.as_function());
        if (!eligible) {
            failed.add(eligible.failure());
            continue;
        }
        selected += static_cast<uint32_t>(*eligible);
    }
    /* (the selection needs every candidate) */
    if (failed)
        return failed.failed();
    if (selected == 0)
        return context.ill_formed(at, "class.dtor",
                                  "no viable destructor found for class '{}'",
                                  Type::of_class(made));
    if (selected > 1)
        return context.ill_formed(at, "class.dtor",
                                  "destructor of class '{}' is ambiguous",
                                  Type::of_class(made));
    return done;
}

/* [temp.inst]: the width of a specialization's bit-field, of its type:
   the pattern's `width`, or what its dependent expression comes to */
Analysed<uint32_t>
TemplateRules::instantiate_bit_width(Substitution &substitution, Location at,
                                     Name name, Type type, uint32_t width,
                                     Optional<ExpressionIndex> dependent)
{
    Optional<int64_t> asked = int64_t{width};
    DeclarationRules declarations(context);
    if (dependent) {
        auto substituted =
            substitution.expression(context.expression(*dependent));
        if (!substituted)
            return substituted.failure();
        auto value = BitFieldRules(context).width_value(at, *substituted);
        if (!value)
            return value.failure();
        asked = *value;
    }
    if (Checked checked =
            BitFieldRules(context).check_bit_field(at, name, type, asked);
        !checked)
        return checked.failure();
    /* (a member class's, of a template itself) */
    if (!asked)
        return context.not_yet(at, "class.bit",
                               "a bit-field of a width that stays dependent");
    return static_cast<uint32_t>(*asked);
}

/* [class.bit]/2: the pattern's unnamed bit-fields written before `member`
   (all, given none) that the specialization has none of yet, of its
   types */
Checked
TemplateRules::instantiate_unnamed_bit_fields(Substitution &substitution,
                                              Class pattern, Class made,
                                              Optional<Declaration> member)
{
    /* (each part's errors are its own) */
    Failures failed;
    size_t have = 0;
    for (auto at = made.first_unnamed_bit_field(); at; have++)
        made.next_unnamed_bit_field(at);
    for (auto at = pattern.first_unnamed_bit_field(); at;) {
        UnnamedBitField field = pattern.next_unnamed_bit_field(at);
        if (member && member->index().precedes(field.before))
            break;
        if (have) {
            have--;
            continue;
        }
        auto type = substitution.type(field.type);
        if (!type) {
            failed.add(type.failure());
            continue;
        }
        if (!*type) {
            failed.add(invalid_type(context, pattern.where(), "temp.inst",
                                    "a bit-field's type invalid with "
                                    "the template's arguments"));
            continue;
        }
        field.type = **type;
        auto width = instantiate_bit_width(substitution, pattern.where(),
                                           Name(0), field.type, field.width,
                                           field.dependent_width);
        if (!width) {
            failed.add(width.failure());
            continue;
        }
        field.width = *width;
        field.dependent_width = none_value;
        context.declare_unnamed_bit_field(made, field);
    }
    if (failed)
        return failed.failed();
    return done;
}

/* the specialization's data member of `member`, of `type`, after the
   unnamed bit-fields written before it */
Analysed<DataMember> TemplateRules::declare_instantiated_data_member(
    Substitution &substitution, Class made, Declaration member, Type type)
{
    Class pattern = *member.scope().owner()->as_class();
    if (Checked before =
            instantiate_unnamed_bit_fields(substitution, pattern, made, member);
        !before)
        return before.failure();
    auto data = member.as_data_member();
    DataMember declared = context.declare_data_member(
        member.where(), member.name(), type, data->is_mutable());
    if (data->bit_width()) {
        auto width =
            instantiate_bit_width(substitution, member.where(), member.name(),
                                  type, data->declared_bit_width(),
                                  member.symbol_attributes().dependent_width);
        if (!width)
            return width.failure();
        context.make_bit_field(declared, *width);
    }
    return declared;
}

/* [class.mem]/7: what follows the members: the unnamed bit-fields written
   after them all */
Checked TemplateRules::instantiate_after_members(Substitution &substitution,
                                                 Class pattern, Class made)
{
    return instantiate_unnamed_bit_fields(substitution, pattern, made,
                                          none_value);
}

/* [temp.inst]/3, [enum.udecl]/2: the class's using-enum-declarations, of
   enumerations outside the template ([enum.udecl]/1), written between two
   members */
Checked TemplateRules::instantiate_using_enums(Class pattern,
                                               Optional<Location> after,
                                               Optional<Location> before)
{
    DeclarationIndex of = pattern.members().owner()->index();
    /* (copied: an instantiation may append) */
    OwnedArray<Context::MemberEnumeratorUsing> own;
    for (const Context::MemberEnumeratorUsing &written :
         context.member_enumerator_usings)
        if (written.of == of &&
            (!after || SourceReader::precedes(*after, written.at)) &&
            (!before || SourceReader::precedes(written.at, *before)))
            own.append(written);
    for (const Context::MemberEnumeratorUsing &written : own) {
        MemberAccessGiven access{.access = written.access,
                                 .written = written.access_written};
        Checked used = done;
        if (written.enumerator)
            used = UsingRules(context).enumerator_used(
                *context.declaration(*written.enumerator).as_enumerator(),
                written.at, access);
        else
            used = UsingRules(context).enumerators_used(
                *context.declaration(*written.qualifier).as_enumeration(),
                written.at, access);
        if (!used)
            return used;
    }
    return done;
}

/* [class.derived]/2: the bases, substituted, in the order written (the
   dependent ones among the others by their position); each complete before
   any is added, so that the bases are one run */
Checked TemplateRules::instantiate_bases(Substitution &substitution,
                                         Class pattern, Class made,
                                         OwnedArray<InstantiatedBase> &bases)
{
    uint32_t next_dependent = 0;
    uint32_t written = 0;
    /* (each base-specifier's errors are its own) */
    Failures failed;
    BaseList plain = pattern.bases();
    auto plain_base = plain.begin();
    while (plain_base != plain.end() ||
           next_dependent < pattern.dependent_base_count()) {
        Type pattern_type = Type::placeholder();
        MemberAccess access = MemberAccess::Public;
        Location where = pattern.where();
        bool virtual_ = false;
        if (next_dependent < pattern.dependent_base_count() &&
            pattern.dependent_base(next_dependent).position == written) {
            Class::DependentBase d = pattern.dependent_base(next_dependent++);
            pattern_type = d.type;
            access = d.access;
            where = d.where;
            virtual_ = d.virtual_;
        } else {
            BaseClass b = *plain_base;
            ++plain_base;
            pattern_type = Type::of_class(b.base);
            access = b.access;
            where = b.where;
            virtual_ = b.virtual_;
        }
        written++;
        OwnedArray<Class> of_specifier;
        /* [class.access]/7: a base-specifier's names are used as from the
           class */
        DeferredAccessCheck access_check(context);
        context.used_by.entity = Declaration(made);
        context.used_by.region = made.members();
        Restore<bool> of_class(substitution.names_class, true);
        Restore<Location> of_base(substitution.point, where);
        failed.add(instantiate_base(substitution, made, pattern_type, where,
                                    of_specifier));
        for (Class base : of_specifier)
            bases.append({.base = base,
                          .access = access,
                          .where = where,
                          .virtual_ = virtual_});
    }
    if (failed)
        return failed.failed();
    return done;
}

void TemplateRules::note_class_requested(Class made)
{
    context.note(*needed_at,
                 "in instantiation of template class '{}' requested here",
                 Type::of_class(made));
}

/* (an attribute's argument is kept as one is) */
static bool is_static_assert(Declaration member)
{
    auto assertion = member.as_static_assert();
    return assertion && assertion->written &&
           !SyntaxElement(SyntaxRef(NodeIndex(assertion->written)))
                .is(SyntaxKind::GnuAttribute);
}

/* [temp.inst]/3: "The implicit instantiation of a class template
   specialization causes the implicit instantiation of the declarations, but
   not of the definitions, ... of the class member functions, member classes,
   scoped member enumerations, static data members, member templates, and
   friends" */
Checked TemplateRules::instantiate_members(Substitution &substitution,
                                           Class pattern, Class made)
{
    EnteredScope body(context, made.members());
    /* ([class.friend]/2: the specialization's member declarations name what
       its friends may) */
    Restore<Context::UsedBy> used_by(
        context.used_by,
        {.entity = Declaration(made), .region = made.members()});
    /* (its members' declared types, a function's parameters too) */
    Restore<bool> empty(substitution.empty_arrays, true);
    ClosureIndex closures = context.next_closure();
    /* (each member is instantiated, after a failure too: one not made
       is refused by name, and its class may lack it) */
    Failures failed;
    bool lost_base = made.has_lost_members();
    Optional<Location> previous;
    for (Declaration member : pattern.members()) {
        /* (an inherited constructor: made from the specialization's own
           using-declaration, below; an implicit member, declared where
           the pattern's own members needed it: the specialization has
           its own) */
        if (auto f = member.as_function();
            f && (f->inherited_from() || f->is_implicit()))
            continue;
        Restore<bool> hard(substitution.diagnoses_failures, true);
        Restore<Location> of_member(substitution.point, member.where());
        failed.add(instantiate_using_enums(pattern, previous, member.where()));
        previous = member.where();
        uint32_t errors = context.errors();
        Checked checked = instantiate_member(substitution, made, member);
        /* (a member enumeration's, whose redeclaration differs) */
        if (checked && context.errors() != errors && needed_at)
            note_class_requested(made);
        /* ([impl.clang]: the members after a static_assert that fails are
           not instantiated, and the class is complete without them) */
        if (!checked && is_static_assert(member) && !context.is_trapping() &&
            checked.failure().why == Failure::Diagnosed) {
            if (needed_at)
                note_class_requested(made);
            context.lose_member(made);
            break;
        }
        if (!checked) {
            /* ([impl.clang]: a member function whose type is invalid is
               no member, and its class is complete without it) */
            if ((member.as_function() || lost_base) && !context.is_trapping() &&
                checked.failure().why == Failure::Diagnosed) {
                if (needed_at)
                    note_class_requested(made);
                continue;
            }
            failed.add(checked);
            context.member_name_refused(made, member.name());
            context.lose_member(made);
        }
    }
    failed.add(instantiate_using_enums(pattern, previous, none_value));
    /* [impl.clang]: those of its members' types are numbered in it */
    context.closures_written_in(closures, made, 0);
    if (failed)
        return failed.failed();
    if (Checked used = instantiate_after_members(substitution, pattern, made);
        !used)
        return used;
    return done;
}

/* [class.mem]/10: the default member initializers, the template's until an
   initialization uses them ([temp.inst]/3: "declarations, but not of the
   definitions"; [impl.clang]) */
void TemplateRules::keep_default_initializers(Class made)
{
    for (Declaration member : made.members()) {
        auto data = member.as_data_member();
        if (!data)
            continue;
        auto origin = member.instantiated_from();
        if (!origin)
            continue;
        /* (`origin`'s may wait for the class it is in to be complete,
           [class.mem]/6) */
        if (origin->as_data_member()->has_default_initializer())
            context.await_member_initializer(*data);
    }
}

#ifdef HACK_TIMED
struct HackTimed {
    Context &c; Class p; unsigned long long t0 = __builtin_ia32_rdtsc(), outer = hack_inner_f;
    Class m;
    HackTimed(Context &c, Class p, Class m) : c(c), p(p), m(m) { hack_inner_f = 0; }
    ~HackTimed() { unsigned long long t = __builtin_ia32_rdtsc() - t0; DiagnosticText out; c.append_type(out, Type::of_class(m)); fprintf(stderr, "IC x %llu ", t - hack_inner_f); hack_text(out); hack_inner_f = outer + (__builtin_ia32_rdtsc() - t0); }
};
#endif
Checked TemplateRules::instantiate_class(Substitution &substitution,
                                         Class pattern, Class made)
{
#ifdef HACK_TIMED
    HackTimed hack(context, pattern, made);
#endif
    /* (clang: a class explicitly instantiated is where it is named) */
    Location named_at =
        context.explicitly_instantiated_at.value_or(pattern.where());
    context.explicitly_instantiated_at = none_value;
    ImmediateAccess immediate(context);
    Diagnostics::Reported reported(context);
    if (Checked room = may_nest(pattern.where()); !room)
        return room;
    Deeper deeper(context.instantiation_depth);
    InstantiationUnit written_in(context, pattern.where());
    /* [class.pre]/2: a specialization of a final class template is final */
    if (pattern.is_final())
        context.make_final(made);
    if (Checked befriended = instantiate_friends(substitution, pattern, made,
                                                 Friends::Elsewhere);
        !befriended)
        return befriended;
    OwnedArray<InstantiatedBase> bases;
    /* (each base-specifier's errors are its own) */
    Failures failed_bases;
    uint32_t errors = context.errors();
    failed_bases.add(instantiate_bases(substitution, pattern, made, bases));
    /* (an access that is not allowed, and no failure) */
    if (!failed_bases && context.errors() != errors && needed_at)
        note_class_requested(made);
    if (Checked aligned = instantiate_alignment(substitution, pattern, made,
                                                Type::of_class(made));
        !aligned)
        return aligned.failure();
    /* (the checks of a written base-clause, which a dependent base
       passed over) */
    for (const InstantiatedBase &base : bases) {
        if (Checked may = BaseClassRules(context).direct_base(made, base.base,
                                                              base.where);
            !may) {
            failed_bases.add(may.failure());
            continue;
        }
        context.add_base(made, base.base, base.access, base.where,
                         base.virtual_);
    }
    if (failed_bases)
        return failed_bases.failed();
    context.bases_complete(made);
    if (Checked members = instantiate_members(substitution, pattern, made);
        !members)
        return members;
    /* (what is used is, all the same) */
    errors = context.errors();
    (void)AccessRules(context).check_specialization(made, pattern);
    if (context.errors() != errors && needed_at)
        note_class_requested(made);
    /* (their types may name the class's members) */
    if (Checked befriended = instantiate_friends(substitution, pattern, made,
                                                 Friends::DeclaredHere);
        !befriended) {
        if (befriended.failure().why == Failure::Unsupported)
            return befriended;
        /* (the class is complete without the friend) */
        if (needed_at && !context.is_trapping())
            context.note(*needed_at,
                         "in instantiation of template class '{}' requested "
                         "here",
                         Type::of_class(made));
    }
    if (pattern.destructor())
        if (Checked selected =
                destructor_selected(substitution, pattern, made, named_at);
            !selected)
            return selected;
    /* [class.mem]/7: complete at its closing brace */
    SpecialMemberRules(context).inherit_constructors(made);
    if (Checked laid_out = ClassRules::flexible_array_members(context, made);
        !laid_out)
        return laid_out.failure();
    keep_default_initializers(made);
    uint32_t before = context.errors();
    ClassCompletion(context).complete(made);
    if (context.errors() != before && needed_at)
        note_class_requested(made);
    AllocationRules(context).completed_class_deallocation(made);
    VirtualFunctionRules(context).completed(made);
    if (Checked aligned =
            strict_enough(context, made.where(), made.symbol_attributes(),
                          Type::of_class(made));
        !aligned)
        return aligned.failure();
    if (Checked checked =
            VirtualFunctionRules(context).exceptions_no_laxer(made);
        !checked)
        return checked;
    if (Checked compared = ComparisonRules(context, made).define(made);
        !compared)
        return compared;
    define_kept_members(made);
    return done;
}

Checked TemplateRules::member_initializer(DataMember member)
{
    Instantiation state = member.initializer_instantiation();
    if (state == Instantiation::NotBegun || state == Instantiation::Defined)
        return done;
    HackShare hack_share(18);
    state = member.initializer_instantiation();
    if (state == Instantiation::NotBegun || state == Instantiation::Defined)
        return done;
    /* [class.mem]/6: written and not yet analysed, its class is not complete
       (clang's words) */
    if (state == Instantiation::Used && !member.default_initializer()) {
        if (auto origin = Declaration(member).instantiated_from()) {
            Instantiation written =
                origin->as_data_member()->initializer_instantiation();
            if (written == Instantiation::Diagnosed ||
                written == Instantiation::Unsupported)
                return instantiation_state(written);
        }
        Class within = *member.scope().owner()->as_class();
        /* (in a template the use is the instantiation's, which asks again) */
        if (within.is_pattern())
            return done;
        while (auto outer = within.scope().owner()) {
            auto c = outer->as_class();
            if (!c)
                break;
            within = *c;
        }
        return context.ill_formed(
            member.where(), "class.mem",
            "default member initializer for '{}' needed within definition of "
            "enclosing class '{}' outside of member functions",
            member.name(), within.name());
    }
    /* [class.mem]/10: one needed while it is itself instantiated (clang's
       words) */
    if (state == Instantiation::Defining)
        return context.ill_formed(member.where(), "class.mem",
                                  "default member initializer for '{}' uses "
                                  "itself",
                                  member.name());
    if (state != Instantiation::Used)
        return instantiation_state(state);
    Substitution substitution(context, member.where());
    if (enclose(*member.scope().owner()->as_class(), substitution))
        return member_initializer(substitution, member);
    Specializations(context).instantiation(member, Instantiation::Unsupported);
    return context.not_yet(member.where(), "temp.inst",
                           "this default member initializer");
}

Checked TemplateRules::member_initializer(Substitution &substitution,
                                          DataMember member)
{
    auto pattern = member.default_initializer();
    if (!pattern)
        /* (the template's own was refused, and reported) */
        return Failed{Failure::Diagnosed};
    Class of = *member.scope().owner()->as_class();
    Specializations(context).instantiation(member, Instantiation::Defining);
    Diagnostics::Reported outside_immediate_context(context);
    DefinitionApart apart(context);
    EnteredScope body(context, of.members());
    MemberInitializerScope scope(context, of);
    ClosureIndex closures = context.next_closure();
    auto value = substitution.initializer(*pattern);
    if (!value) {
        Instantiation state = Instantiation::Unsupported;
        if (value.failure().why == Failure::Diagnosed)
            state = Instantiation::Diagnosed;
        Specializations(context).instantiation(member, state);
        return value.failure();
    }
    context.closures_written_in(closures, member, 0);
    if (of.local_type())
        LocalClassRules(context).initializer(*value, member.type());
    context.default_member_initializer(member, *value);
    Specializations(context).instantiation(member, Instantiation::Defined);
    return SourceLocationRules(context).bind_initializer(member);
}

/* what the explicit-specifier of `pattern` is with the arguments */
Analysed<InstantiatedExplicit>
TemplateRules::explicit_of(Substitution &substitution, Function pattern)
{
    InstantiatedExplicit made{.always = pattern.is_explicit()};
    auto condition = pattern.explicit_condition();
    if (!condition)
        return made;
    uint32_t errors = context.errors();
    /* (an expansion of a pack of the class and one of the member template:
       kept as written, both substituted with the template's arguments) */
    Restore<bool> partial(substitution.partial, true);
    substitution.mixed = false;
    Analysed<Expression> value(*condition);
    {
        Diagnostics::Trap trap(context);
        value = substitution.expression(*condition);
    }
    if (substitution.mixed) {
        made.condition = *condition;
        return made;
    }
    if (!value && value.failure().why == Failure::Diagnosed)
        value = substitution.expression(*condition);
    if (!value)
        return value.failure();
    /* (a function it calls was ill-formed when instantiated) */
    if (context.errors() != errors)
        return Failed{Failure::Diagnosed};
    auto known = ExpressionRules(context).exception_specification(
        value->where(), *value, "explicit specifier argument");
    if (!known)
        return known.failure();
    if (known->state == ExceptionState::Dependent)
        made.condition = *value;
    else if (known->non_throwing)
        made.always = true;
    return made;
}

void TemplateRules::make_explicit(Function made, InstantiatedExplicit as)
{
    if (as.always)
        made.mark_explicit(context);
    if (as.condition)
        made.explicit_if(context, *as.condition);
}

Checked TemplateRules::instantiate_explicit(Substitution &substitution,
                                            Function pattern, Function made)
{
    auto explicit_ = explicit_of(substitution, pattern);
    if (!explicit_)
        return explicit_.failure();
    make_explicit(made, *explicit_);
    return done;
}

Checked TemplateRules::instantiate_alignment(Substitution &substitution,
                                             Declaration pattern,
                                             Declaration made, Type type)
{
    SymbolAttributes of_pattern = pattern.symbol_attributes();
    if (!of_pattern.asks_alignment() && !of_pattern.trivial_abi &&
        !of_pattern.signs_vtable)
        return done;
    SymbolAttributes asked;
    asked.signs_vtable = of_pattern.signs_vtable;
    asked.trivial_abi = of_pattern.trivial_abi;
    asked.alignas_ = of_pattern.alignas_;
    asked.alignment = of_pattern.alignment;
    asked.packed = of_pattern.packed;
    asked.alignment_limit = of_pattern.alignment_limit;
    asked.displacement = of_pattern.displacement;
    asked.empty_bases = of_pattern.empty_bases;
    asked.alias_alignment = of_pattern.alias_alignment;
    asked.dependent_of_alias = of_pattern.dependent_of_alias;
    if (of_pattern.dependent_alignment) {
        /* (one or several, each perhaps an expansion's elements) */
        Expression patterns =
            context.expression(*of_pattern.dependent_alignment);
        ScratchFrame<Expression> values(context.scratch);
        if (patterns.kind() == ExpressionKind::BracedList) {
            for (Expression one : patterns.arguments())
                if (Checked substituted =
                        substitution.operand_of_list(one, values);
                    !substituted)
                    return substituted.failure();
        } else if (Checked substituted =
                       substitution.operand_of_list(patterns, values);
                   !substituted) {
            return substituted.failure();
        }
        for (Expression value : values) {
            /* (of a member template's class, for its own instantiation) */
            if (value.is_type_dependent() || value.is_value_dependent()) {
                add_dependent_alignment(context, asked, value);
                continue;
            }
            auto bytes =
                alignment_value(context, made.where(), value, asked.alignas_);
            if (!bytes)
                return bytes.failure();
            /* [ext:gnu_attributes] of a typedef-name, the type's
               alignment for what is declared through it */
            if (asked.dependent_of_alias) {
                asked.alias_alignment = *bytes;
                asked.dependent_of_alias = false;
            }
            if (!of_pattern.dependent_of_alias || made.as_variable())
                asked.alignment = std::max(asked.alignment, *bytes);
        }
    }
    if (!made.as_class() && !made.as_type_alias())
        if (Checked checked = strict_enough(context, made.where(), asked, type);
            !checked)
            return checked;
    made.add_symbol_attributes(context, asked);
    return done;
}

Checked TemplateRules::substituted_alias(Declaration made, Type type,
                                         AliasAlignment alias)
{
    if (!alias)
        return done;
    bool reference = false;
    if (auto referred = type.as_reference()) {
        type = referred->referred();
        reference = true;
    }
    bool array = false;
    while (auto elements = type.as_array()) {
        type = elements->element();
        array = true;
    }
    if (auto pointer = type.as_pointer()) {
        context.carry_alignment(pointer->pointee(), Context::Carried::Pointee);
        return done;
    }
    if (type.is_dependent() || alias.dependent)
        return context.not_yet(made.where(), "dcl.align",
                               "a dependent typedef-name of another "
                               "alignment");
    auto natural = context.layout(type);
    if (!natural)
        return context.not_yet(made.where(), "dcl.align",
                               "a typedef-name's alignment of this type");
    if (array && natural->size % alias.bytes != 0)
        return context.not_yet(made.where(), "dcl.array",
                               "array elements more aligned than their "
                               "size");
    SymbolAttributes asked;
    asked.alias_alignment = alias.bytes;
    if (made.as_variable() && !reference && alias.bytes > natural->alignment)
        asked.alignment = alias.bytes;
    made.add_symbol_attributes(context, asked);
    return done;
}

/* [temp.inst]/3: `written`, a type of a member template's declaration,
   with its class's arguments, its own parameters left (none: it stays as
   written, an expansion of both's packs) */
Analysed<Optional<Type>>
TemplateRules::member_template_type(Substitution &substitution, Type written,
                                    Location at, const char *what)
{
    /* [abi:mangling-compression]: an expansion of a pack of the class and
       one of the member template is known when the template's arguments
       are, both substituted then */
    Restore<bool> partial(substitution.partial, true);
    substitution.mixed = false;
    Analysed<Optional<Type>> type(Optional<Type>{});
    {
        /* (the substitution's own message is replaced by the one below,
           which the trap must not swallow) */
        Diagnostics::Trap trap(context);
        type = substitution.type(written);
    }
    if (substitution.mixed)
        return Optional<Type>(none_value);
    if (!type && type.failure().why == Failure::Diagnosed)
        type = Optional<Type>(none_value);
    else if (!type)
        return type.failure();
    if (!*type)
        return context.ill_formed(
            at, "temp.inst", "{} invalid with the template's arguments", what);
    return *type;
}

/* [temp.inst]/3: the types of a member template's non-type parameters and
   default type arguments with its class's arguments */
Checked TemplateRules::member_parameters(Substitution &substitution,
                                         Template declared)
{
    bool dependent = false;
    for (TemplateParameter parameter : declared.parameters())
        /* (a member class or enumeration of the pattern is no dependent
           type) */
        dependent =
            dependent || parameter.kind == TemplateParameterKind::Template ||
            (parameter.kind == TemplateParameterKind::NonType &&
             !context.bound_type(parameter.type).is_arithmetic()) ||
            (parameter.kind == TemplateParameterKind::Type &&
             parameter.default_type != StoredType() &&
             !context.bound_type(parameter.default_type).is_arithmetic());
    if (!dependent)
        return done;
    ScratchFrame<TemplateParameter> parameters(context.scratch);
    for (TemplateParameter parameter : declared.parameters()) {
        /* [temp.param]/17: an expansion of the class's packs is expanded
           for each argument (parameter_type()) */
        if (parameter.kind == TemplateParameterKind::NonType &&
            !context.bound_type(parameter.type).as_pack_expansion()) {
            auto type = member_template_type(
                substitution, context.bound_type(parameter.type),
                declared.where(), "a template parameter's type");
            if (!type)
                return type.failure();
            if (*type)
                parameter.type = (*type)->stored();
        } else if (parameter.kind == TemplateParameterKind::Type &&
                   parameter.default_type != StoredType()) {
            auto type = member_template_type(
                substitution, context.bound_type(parameter.default_type),
                declared.where(), "a default template argument");
            if (!type)
                return type.failure();
            if (*type)
                parameter.default_type = (*type)->stored();
        } else if (Checked made = substitution.instantiate_head(parameter);
                   !made) {
            return made;
        }
        parameters.append(parameter);
    }
    context.replace_template_parameters(declared, parameters);
    return done;
}

/* [expr.prim.this]/2: what `*this` is in the declaration of `pattern`'s
   instance, a member of `of` (none: a static one's) */
Optional<Type> TemplateRules::object_of_declaration(Optional<Class> of,
                                                    Function pattern)
{
    if (!of || (!pattern.object_class() && !pattern.is_constructor()))
        return none_value;
    return Type::of_class(*of).qualified(pattern.object_qualifiers());
}

/* [class.mem]/5: "A member shall not be declared twice in the
   member-specification": two functions the class's arguments make one
   (f(T) and f(int)); constrained ones are told apart by their clauses */
Checked TemplateRules::not_declared_twice(Location at, Name name, Type returns,
                                          const FunctionParameters &parameters)
{
    LookupResult here = context.declarations_here(name);
    for (auto it = here.begin(); it != here.end(); ++it) {
        auto other = (*it).as_function();
        if (!other || it.entry().is_using() ||
            other->trailing_requires_clause() ||
            !(other->parameters() == context.parameter_list(parameters)) ||
            (name.is_conversion() &&
             !(other->declared_return_type() == returns)))
            continue;
        return context.ill_formed(at, "class.mem",
                                  "the template's arguments make two member "
                                  "functions '{}' of one signature",
                                  name);
    }
    return done;
}

/* [dcl.fct]/11: "Functions shall not have a return type of type array or
   function", as a specialization's arguments make it */
Checked TemplateRules::returnable(Location at, Type returns)
{
    if (returns.as_array() || returns.as_function_type())
        return context.ill_formed(
            at, "dcl.fct", "function cannot return the type '{}'", returns);
    return done;
}

/* (instantiate_member's of a member function; apart, its locals out of
   the frame the instantiations recurse through) */
[[gnu::noinline]] Checked
TemplateRules::instantiate_member_function(Substitution &substitution,
                                           Class made, Declaration member)
{
    Location at = member.where();
    auto function = member.as_function();
    DeclaratorScope in(context, context.scope(),
                       object_of_declaration(made, *function));
    /* [class.dtor]/4: the destructor is the one of the prospective
       destructors overload resolution selects */
    auto eligible = eligible_member(substitution, *function);
    if (!eligible)
        return eligible.failure();
    if (!*eligible && member.name().is_destructor())
        return done;
    if (member.name().is_destructor() && made.destructor())
        return done;
    auto returns_substituted =
        substitution.type(function->declared_return_type());
    if (!returns_substituted)
        return returns_substituted.failure();
    Optional<Type> returns = *returns_substituted;
    Optional<FunctionParameters> parameters;
    if (returns) {
        auto substituted = substitution.parameters(*function);
        if (!substituted)
            return substituted.failure();
        parameters = *substituted;
    }
    if (!parameters && !returns)
        for (Context::ConversionOperator op : context.conversion_operators)
            if (op.function == *function)
                at = op.where;
    if (!parameters)
        return invalid_type(context, at, "temp.inst",
                            "a member function's type invalid "
                            "with the template's arguments");
    if (Checked returned = returnable(at, *returns); !returned)
        return returned;
    if (!function->trailing_requires_clause() && !member.name().is_destructor())
        if (Checked once =
                not_declared_twice(at, member.name(), *returns, *parameters);
            !once)
            return once;
    if (member.name().is_operator())
        (void)OperatorFunctionRules(context).postfix_parameter(
            member.name(), context.parameter_list(*parameters), true);
    /* ([impl.clang]: a constructor whose explicit-specifier is ill-formed
       is not declared) */
    auto explicit_ = explicit_of(substitution, *function);
    if (!explicit_)
        return explicit_.failure();
    Function declared =
        context.declare_function(at, member.name(), *returns, *parameters,
                                 false, function->constexpr_kind(), false);
    if (function->is_static_member())
        declared.mark_static_member(context);
    if (function->trailing_requires_clause())
        context.instantiated_from(declared, member);
    if (member.name().is_destructor())
        declared.mark_destructor_of(context, made);
    else if (function->is_constructor()) {
        declared.mark_constructor_of(context, made, *eligible);
        if (copy_member(declared, made))
            declared.mark_copying_constructor(context, made, *eligible);
    }
    if (!*eligible)
        declared.mark_ineligible(context);
    if (declared.object_class() && !declared.is_constructor())
        if (Checked checked = VirtualFunctionRules(context).instantiated(
                declared, made, *function);
            !checked)
            return checked.failure();
    if (declared.is_static_member())
        if (Checked checked =
                VirtualFunctionRules(context).static_overrides_none(declared,
                                                                    made);
            !checked)
            return checked.failure();
    if (function->is_explicit())
        declared.mark_explicit(context);
    if (function->is_defaulted_later() &&
        ComparisonRules::is_comparison(function->name())) {
        /* ([temp.inst]/3: not its definition, substituted_body's) */
    } else if (function->is_defaulted() &&
               ComparisonRules::is_comparison(function->name()))
        (void)ComparisonRules(context, made).declared(declared, made);
    else if (function->is_defaulted())
        declared.mark_defaulted_in(context, made);
    if (function->is_deleted())
        declared.mark_deleted(context, function->deleted_message());
    make_explicit(declared, *explicit_);
    /* [temp.inst]/4: defined where it is used, as an inline function
       is */
    declared.mark_inline(context);
    context.member_accessed(declared, member.member_access(),
                            member.access_written());
    context.instantiated_from(declared, member);
    return done;
}

/* whether `kept`, an explicit specialization a class template keeps, is for
   `arguments` with the class's in `substitution` */
bool TemplateRules::specialized_for(
    Substitution &substitution, Template kept,
    CheckedSpan<const TemplateArgument> arguments)
{
    ScratchFrame<TemplateArgument> given(context.scratch);
    auto valid = substitution.substituted_complete_arguments(
        *kept.partial_of()->as_dependent_specialization(), given);
    bool same = valid && *valid && given.size() == arguments.size();
    for (auto [mine, theirs] : std::views::zip(given, arguments))
        same = same && equivalent(mine, theirs) == Equivalence::Same;
    return same;
}

/* [temp.expl.spec]/3, [class.mem]/5, [basic.def.odr]/1 ([impl.clang]: a
   class template declared twice is not looked for) */
Checked TemplateRules::specialized_once(Substitution &substitution,
                                        Template member)
{
    /* (the newest first) */
    for (Optional<Template> later = member.first_partial(); later;
         later = later->next_partial()) {
        if (later->parameter_count())
            continue;
        for (Optional<Template> first = later->next_partial(); first;
             first = first->next_partial()) {
            if (first->parameter_count())
                continue;
            ScratchFrame<TemplateArgument> given(context.scratch);
            auto valid = substitution.substituted_complete_arguments(
                *later->partial_of()->as_dependent_specialization(), given);
            if (!valid || !*valid ||
                !specialized_for(substitution, *first, given.span()))
                continue;
            if (member.templated() == DeclarationKind::Variable) {
                Failed failed =
                    context.ill_formed(later->where(), "class.mem",
                                       "duplicate member '{}'", member.name());
                context.note(first->where(), "previous declaration is here");
                return failed;
            }
            if (!first->pattern() || !later->pattern())
                continue;
            Failed failed = context.ill_formed(
                later->where(), "basic.def.odr", "redefinition of '{}'",
                Specializations(context).written(member, given.span()));
            context.note(first->where(), "previous definition is here");
            return failed;
        }
    }
    return done;
}

/* [temp.inst]/3: a member template's declaration, with the class's
   arguments: a template of the specialization, its own parameters left
   ([temp.mem]/1) */
[[gnu::noinline]] Checked
TemplateRules::instantiate_member_template(Substitution &substitution,
                                           Class made, Declaration member)
{
    Location at = member.where();
    auto t = member.as_template();
    /* a member class template: its specializations made with the
       class's arguments too (enclose) */
    if (t->templated() != DeclarationKind::Function) {
        Template made_template = context.declare_member_template(
            at, member.name(), *t, t->pattern());
        context.member_accessed(made_template, member.member_access(),
                                member.access_written());
        context.instantiated_from(made_template, member);
        if (Checked own = member_parameters(substitution, made_template); !own)
            return own;
        Optional<Type> written;
        if (auto pattern = t->pattern()) {
            if (auto alias = pattern->as_type_alias())
                written = *alias;
            else if (auto variable = pattern->as_variable();
                     variable && !variable->declared_type().has_placeholder())
                written = variable->type();
        }
        if (written && written->is_dependent())
            if (auto valid = member_template_type(substitution, *written, at,
                                                  "a member template's type");
                !valid)
                return valid.failure();
        return specialized_once(substitution, *t);
    }
    if (!t->pattern())
        return context.not_yet(at, "temp.mem",
                               "a member function template declared "
                               "alone, instantiated");
    Function pattern = *t->pattern()->as_function();
    DeclaratorScope in(context, context.scope(),
                       object_of_declaration(made, pattern));
    Restore<bool> partial(substitution.partial, true);
    substitution.mixed = false;
    auto returns_substituted =
        substitution.type(pattern.declared_return_type());
    if (!returns_substituted && !substitution.mixed)
        return returns_substituted.failure();
    /* (an expansion of a pack of the class and one of the member template:
       kept as written, both substituted with the template's arguments) */
    Optional<Type> returns = pattern.declared_return_type();
    if (!substitution.mixed)
        returns = *returns_substituted;
    substitution.mixed = false;
    Optional<FunctionParameters> parameters;
    if (returns) {
        auto substituted = substitution.parameters(pattern);
        if (!substituted)
            return substituted.failure();
        parameters = *substituted;
    }
    if (!parameters)
        return invalid_type(context, at, "temp.inst",
                            "a member function template's type "
                            "invalid with the template's "
                            "arguments");
    if (Checked returned = returnable(at, *returns); !returned)
        return returned;
    auto explicit_ = explicit_of(substitution, pattern);
    if (!explicit_)
        return explicit_.failure();
    Function declared = context.declare_hidden_function(
        made.members(), at, member.name(), *returns, *parameters,
        pattern.constexpr_kind());
    if (pattern.is_static_member())
        declared.mark_static_member(context);
    if (pattern.is_constructor())
        declared.mark_constructor_template_of(context, made);
    if (pattern.is_deleted())
        declared.mark_deleted(context, pattern.deleted_message());
    make_explicit(declared, *explicit_);
    declared.mark_inline(context);
    context.instantiated_from(declared, pattern);
    Template made_template =
        context.declare_member_template(at, member.name(), *t, declared);
    if (Checked own = member_parameters(substitution, made_template); !own)
        return own.failure();
    context.member_accessed(made_template, member.member_access(),
                            member.access_written());
    context.instantiated_from(made_template, member);
    /* [class.mem]/5: nor a member template twice */
    const bool hack_system = context.in_system_header(at);
    LookupResult here = context.declarations_here(member.name());
    for (auto it = here.begin(); it != here.end() && !hack_system; ++it) {
        auto other = (*it).as_template();
        if (other && !it.entry().is_using() && !(*other == made_template) &&
            other->templated() == DeclarationKind::Function &&
            equivalent(*other, made_template) == Equivalence::Same)
            return context.ill_formed(at, "class.mem",
                                      "the template's arguments make two "
                                      "member function templates '{}' of "
                                      "one signature",
                                      member.name());
    }
    return UsingRules(context).hide_equivalent_templates(at, made_template);
}

Checked TemplateRules::instantiate_property(Substitution &substitution,
                                            Property pattern)
{
    Declaration member = pattern;
    Location at = member.where();
    auto substituted = substitution.type(pattern.type());
    if (!substituted)
        return substituted.failure();
    if (!*substituted)
        return invalid_type(context, at, "temp.inst",
                            "a property's type invalid with the "
                            "template's arguments");
    Property declared = context.declare_property(
        at, member.name(), **substituted, pattern.getter(), pattern.setter());
    context.member_accessed(declared, member.member_access(),
                            member.access_written());
    context.instantiated_from(declared, member);
    return done;
}

Checked TemplateRules::instantiate_data_member(Substitution &substitution,
                                               Class made, DataMember pattern)
{
    Declaration member = pattern;
    Location at = member.where();
    AliasAlignment named;
    auto type_substituted = substitution.type_keeping(pattern.type(), named);
    if (!type_substituted)
        return type_substituted.failure();
    Optional<Type> type = *type_substituted;
    if (!type)
        return invalid_type(context, at, "temp.inst",
                            "a data member's type invalid with the "
                            "template's arguments");
    /* [temp.spec]/8: "If a function declaration acquired its function type
       through a dependent type without using the syntactic form of a function
       declarator, the program is ill-formed." */
    if (type->as_function_type())
        return context.ill_formed(at, "temp.spec",
                                  "data member instantiated with function "
                                  "type '{}'",
                                  *type);
    /* [class.mem]/15: "The type of a non-static data member shall not
       be an incomplete type": not this class, being defined */
    if (Checked complete_type = complete(*type); !complete_type)
        return complete_type.failure();
    if (!type->is_complete() && !type->is_instantiation_dependent() &&
        !type->as_array())
        return context.ill_formed(at, "class.mem",
                                  "field has incomplete type '{}'", *type);
    if (Checked checked =
            not_abstract(context, at, *type, AbstractUse::DataMember);
        !checked)
        return checked;
    if (Checked checked = AnonymousUnionRules(context).no_reference_in_union(
            made, at, member.name(), *type);
        !checked)
        return checked;
    auto made_member =
        declare_instantiated_data_member(substitution, made, member, *type);
    if (!made_member)
        return made_member.failure();
    DataMember declared = *made_member;
    context.member_accessed(declared, member.member_access(),
                            member.access_written());
    context.data_member_accessed(made, member.member_access());
    declared.add_advice(context, member.symbol_attributes().advice);
    context.instantiated_from(declared, member);
    if (member.symbol_attributes().no_unique_address)
        declared.mark_overlapping(context);
    if (pattern.anonymous_class()) {
        type->as_class()->become_anonymous(context, declared);
        if (Checked bound = AnonymousUnionRules(context).bind_anonymous(
                *type->as_class(), "union");
            !bound)
            return bound;
        AnonymousUnionRules(context).names_accessed(
            *type->as_class(), member.member_access(), member.access_written());
    }
    if (Checked aligned =
            instantiate_alignment(substitution, member, declared, *type);
        !aligned)
        return aligned;
    return substituted_alias(declared, *type, named);
}

/* [namespace.udecl]: a using-declaration of a dependent class's member */
Checked TemplateRules::instantiate_using(Substitution &substitution, Class made,
                                         Declaration member)
{
    BaseUsing using_ = *member.as_base_using();
    Location at = member.where();
    OwnedArray<Type> qualifiers;
    /* (a conversion function's: UsingRules::converting_qualifier) */
    Type written = using_.qualifier;
    Type pattern = written;
    if (auto pack = written.as_pack_expansion())
        pattern = *pack;
    Optional<Type> converts_to;
    if (auto to = pattern.dependent_name_arguments();
        to && pattern.as_dependent_name()->name.is_conversion()) {
        auto converted = substitution.type(to->argument_type(0));
        if (!converted)
            return converted.failure();
        if (!*converted)
            return context.ill_formed(at, "namespace.udecl",
                                      "a using-declaration's type "
                                      "invalid with the template's "
                                      "arguments");
        converts_to = **converted;
        Type of = pattern.as_dependent_name()->qualifier;
        if (written.as_pack_expansion())
            written = context.pack_expansion(of);
        else
            written = of;
    }
    /* (a member its qualifier names that the class may not is the
       using-declaration's error) */
    Restore<Location> naming(substitution.point, at);
    Restore<bool> of_member(substitution.names_class, true);
    auto valid = expanded(substitution, written, qualifiers);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return context.ill_formed(at, "namespace.udecl",
                                  "a using-declaration's class invalid "
                                  "with the template's arguments");
    for (Type qualifier : qualifiers)
        if (Checked declared = UsingRules(context).instantiated_using(
                made, member, qualifier, converts_to);
            !declared)
            return declared;
    return done;
}

/* [temp.res]/8: a static_assert, evaluated with these arguments (kept
   again when they are an enclosing template's parameters) */
/* HACK: std::is_*'s assertion that its argument is complete */
static bool hack_assertion_holds(Context &context, Class made)
{
    Declaration d(made);
    size_t n;
    const char *name = context.spelling(d.name(), &n);
    if (n < 5 || (strncmp(name, "is_", 3) != 0 && strncmp(name, "__is_", 5) != 0))
        return false;
    auto s = made.specialization();
    if (!s || !context.in_system_header(d.where()) || !hack_in_std(d))
        return false;
    auto fine = [&](const TemplateArgument &a) {
        if (a.kind != TemplateArgumentKind::Type || a.expansion)
            return false;
        Type t = context.bound_type(a.type);
        if (t.is_dependent())
            return false;
        if (t.as_reference())
            return true;
        t = t.element_type();
        if (auto c = t.as_class())
            return c->is_defined();
        return !t.as_enumeration();
    };
    for (uint32_t i = 0; i < s->argument_count(); i++) {
        TemplateArgument a = s->argument(i);
        if (a.kind == TemplateArgumentKind::Pack) {
            Specialization p = context.specialization(a.pack());
            for (uint32_t k = 0; k < p.argument_count(); k++)
                if (!fine(p.argument(k)))
                    return false;
        } else if (!fine(a))
            return false;
    }
    return true;
}

Checked TemplateRules::instantiate_static_assert(Substitution &substitution,
                                                 Class made, Declaration member)
{
    MemberAssertion assertion = *member.as_static_assert();
    Location at = member.where();
    if (hack_assertion_holds(context, made))
        return done;
    auto condition = substitution.expression(assertion.condition);
    if (!condition)
        return condition.failure();
    if (condition->is_type_dependent() || condition->is_value_dependent()) {
        context.keep_static_assert(
            at, {.condition = *condition, .written = assertion.written});
        return done;
    }
    return StaticAssertRules(context).instantiated_assertion(assertion.written,
                                                             *condition, at);
}

/* [temp.inst]/3: a static data member's declaration; its in-class
   initializer with it (clang's: the value a constant use reads) */
Checked TemplateRules::instantiate_static_member(Substitution &substitution,
                                                 Variable pattern)
{
    Declaration member = pattern;
    Location at = member.where();
    Optional<Type> type;
    AliasAlignment named;
    Optional<Expression> converted_initializer;
    ClosureIndex closures = context.next_closure();
    if (pattern.declared_type().has_placeholder()) {
        auto deduced = substitution.deduced(pattern);
        if (!deduced)
            return deduced.failure();
        type = deduced->type;
        converted_initializer = deduced->initializer;
    } else {
        auto type_substituted =
            substitution.type_keeping(pattern.type(), named);
        if (!type_substituted)
            return type_substituted.failure();
        type = *type_substituted;
    }
    if (!type)
        return invalid_type(context, at, "temp.inst",
                            "a static data member's type invalid "
                            "with the template's arguments");
    /* [basic.types]/8: void is no object type */
    if (type->is_void())
        return incomplete_variable_type(context, at, *type);
    /* [temp.spec]/8 */
    if (type->as_function_type())
        return context.ill_formed(at, "temp.spec",
                                  "static data member instantiated with "
                                  "function type '{}'",
                                  *type);
    /* [temp.inst]/3: a static data member's definition is instantiated
       where it is used: here an inline one's initialization that its
       class's constructor is to do, the class not complete yet; or one
       that a const object may not go without ([dcl.init]/7) */
    Type element = type->element_type();
    bool later =
        !pattern.initializer() && (element.as_class() || element.is_const());
    /* [temp.inst]/3: a definition's initializer is instantiated with
       it, where it is needed; [impl.clang]: but not one a
       placeholder's type is deduced from, nor a declaration's */
    bool deferred = pattern.initializer() &&
                    (pattern.is_inline() || pattern.is_constexpr()) &&
                    !pattern.declared_type().has_placeholder();
    /* [dcl.constexpr]/1: a constexpr static data member is inline */
    Variable declared = context.declare_variable(
        at, member.name(), *type,
        {.duration = StorageDuration::Static,
         .constexpr_ = pattern.is_constexpr(),
         .internal = false,
         .defined = !later && !deferred && pattern.is_defined() &&
                    !pattern.is_defined_outside(),
         .inline_ = pattern.is_inline() || pattern.is_constexpr(),
         .constinit_ = pattern.is_constinit(),
         .thread_ = pattern.thread_storage()});
    context.member_accessed(declared, member.member_access(),
                            member.access_written());
    context.instantiated_from(declared, member);
    if (Checked aligned =
            instantiate_alignment(substitution, member, declared, *type);
        !aligned)
        return aligned;
    if (Checked kept = substituted_alias(declared, *type, named); !kept)
        return kept;
    Optional<Expression> initializer = pattern.initializer();
    if (!initializer || deferred || pattern.is_initialized_outside())
        return done;
    return initialize_static_member(substitution, pattern, declared, *type,
                                    converted_initializer, closures);
}

/* ... `converted_initializer`: where `type` was deduced from it; `closures`: the
   first of its declaration's */
Checked TemplateRules::initialize_static_member(
    Substitution &substitution, Variable pattern, Variable declared, Type type,
    Optional<Expression> converted_initializer, ClosureIndex closures)
{
    Location at = Declaration(pattern).where();
    Expression initializer = *pattern.initializer();
    /* [class.static.data]/4: "If a non-volatile non-inline const static
       data member is of integral or enumeration type, its declaration
       in the class definition can specify a brace-or-equal-initializer" */
    DeclarationRules declarations(context);
    if (!declared.is_inline() && !pattern.is_defined())
        if (Checked allowed =
                VariableRules(declarations).initialized_in_its_class(at, type);
            !allowed)
            return allowed;
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable,
                  .written = SyntaxElement()});
    Analysed<Expression> value(initializer);
    if (converted_initializer)
        value = *converted_initializer;
    else
        value = substitution.expression(initializer);
    if (value.diagnosed())
        initialization.check_omitted_elements(declared, at);
    if (!value)
        return value.failure();
    context.closures_written_in(closures, declared, 0);
    Expression initial = *value;
    /* [dcl.init]/17: copy-initialized (the pattern's conversion was to
       a dependent type) */
    if (!(initial.type() == type)) {
        auto converted = initialization.copy_initialize(type, initial);
        if (!converted)
            return converted.failure();
        initial = *converted;
    }
    if (Checked checked = initialization.check_constexpr(at, declared, initial);
        !checked)
        return checked;
    if (Checked checked = initialization.check_constinit(at, declared, initial);
        !checked)
        return checked;
    context.initialize_variable(declared, initial);
    return initialization.fold_static_member(declared, initial);
}

Checked TemplateRules::instantiate_member_alias(Substitution &substitution,
                                                Declaration member)
{
    Location at = member.where();
    AliasAlignment named;
    Restore<Location> written_at(substitution.point, at);
    auto type_substituted =
        substitution.type_keeping(*member.as_type_alias(), named);
    if (!type_substituted)
        return type_substituted.failure();
    Optional<Type> type = *type_substituted;
    if (!type)
        return invalid_type(context, at, "temp.inst",
                            "a member typedef's type invalid with "
                            "the template's arguments");
    Declaration declared = context.declare_type_alias(at, member.name(), *type);
    declared.add_advice(context, member.symbol_attributes().advice);
    context.member_accessed(declared, member.member_access(),
                            member.access_written());
    if (Checked aligned =
            instantiate_alignment(substitution, member, declared, *type);
        !aligned)
        return aligned;
    return substituted_alias(declared, *type, named);
}

Checked TemplateRules::instantiate_member(Substitution &substitution,
                                          Class made, Declaration member)
{
    Location at = member.where();
    if (auto property = member.as_property())
        return instantiate_property(substitution, *property);
    if (auto data = member.as_data_member())
        return instantiate_data_member(substitution, made, *data);
    if (member.as_function())
        return instantiate_member_function(substitution, made, member);
    if (member.as_template())
        return instantiate_member_template(substitution, made, member);
    if (member.as_base_using())
        return instantiate_using(substitution, made, member);
    DeclarationRules declarations(context);
    if (member.as_dependent_friend())
        return FriendRules(declarations)
            .instantiated_friend(substitution, made, member);
    if (member.as_static_assert())
        return instantiate_static_assert(substitution, made, member);
    if (auto variable = member.as_variable())
        return instantiate_static_member(substitution, *variable);
    if (member.as_type_alias())
        return instantiate_member_alias(substitution, member);
    /* [temp.inst]/3: a member class's declaration, its definition where it
       must be complete */
    if (auto nested = member.as_class()) {
        Class declared =
            context.declare_class(at, member.name(), nested->key());
        context.instantiated_from(declared, member);
        context.member_accessed(declared, member.member_access(),
                                member.access_written());
        return done;
    }
    /* ... a member enumeration's (an unscoped one's enumerators are
       members too, instantiated after it) */
    if (auto enumeration = member.as_enumeration())
        return EnumeratorRules(context).instantiated_enumeration(substitution,
                                                                 *enumeration);
    /* (declared with its enumeration: an unscoped one's definition where
       it stands, at its first) */
    if (auto enumerator = member.as_enumerator()) {
        Enumeration pattern = enumerator->enumeration();
        auto mapped = substitution.declaration(pattern);
        if (!mapped || Declaration(*mapped).is_defined() ||
            !(*pattern.enumerators().begin() == *enumerator))
            return done;
        return EnumeratorRules(context).instantiated_enumerators(
            substitution, *mapped->as_enumeration(), pattern);
    }
    return context.not_yet(at, "temp.inst",
                           "this member of a class template instantiated");
}

} // namespace cplusplus::sema

} // extern "C++"
