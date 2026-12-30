/*
 * virtual-functions.cpp: [class.virtual] virtual functions: which member
 * functions are virtual, which they override, and the rules of
 * overriding; their slots in the class's virtual table
 * ([abi:vtable-components]).
 */
module;

#include <ranges>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_class;
import :rules_declaration;
import :rules_template;
import :context;
import :model;

extern "C++" {

namespace cplusplus::sema
{

void VirtualFunctionRules::virt_specifiers(SyntaxElement seq,
                                           VirtualSpecifiers &out) const
{
    if (!seq)
        return;
    syntax::VirtSpecifierWords words = syntax::virt_specifier_words(seq);
    for (SyntaxElement word : std::views::take(words.words, words.count)) {
        if (context.spells(word, "override"))
            out.override_ = word;
        else if (context.spells(word, "final") ||
                 context.spells(word, "__final"))
            out.final_ = word;
    }
}

/* [class.virtual]/2: "If a virtual member function vf is declared in a
   class Base and in a class Derived, derived directly or indirectly from
   Base, a member function vf with the same name, parameter-type-list,
   cv-qualification, and ref-qualifier (or absence of same) as Base::vf is
   declared, then Derived::vf overrides Base::vf"; [class.dtor]/13: a
   destructor overrides a base's virtual destructor: the nearest one of
   each path into the bases of `of`, added to `out` (a class once, however
   many paths lead to it).  Gives a virtual function met that `f` is an
   overload of only by [over.load]/2.3's rule, one with a ref-qualifier and
   the other without */
static Optional<Function>
overridden_functions(Function f, Class of, OwnedArray<Function> &out,
                     IndexSet<DeclarationIndex> &searched)
{
    Optional<Function> hidden;
    for (BaseClass base : of.bases()) {
        if (!base.base.is_polymorphic() || !searched.insert(base.base.index()))
            continue;
        VirtualNamesakes found = virtual_namesakes(base.base, f);
        if (found.same) {
            out.append(*found.same);
            continue;
        }
        if (found.hidden)
            hidden = found.hidden;
        if (auto deeper = overridden_functions(f, base.base, out, searched))
            hidden = deeper;
    }
    return hidden;
}

/* [impl.clang]: `f` hides `hidden`, by its ref-qualifier or the other's
   alone: an error */
[[gnu::cold]] static Failed hides_by_ref_qualifier(Context &context, Function f,
                                                   Function hidden)
{
    RefQualifier ref = f.parameters().object_qualifiers().ref;
    RefQualifier theirs = hidden.parameters().object_qualifiers().ref;
    Failed failed;
    if (ref != RefQualifier::None)
        failed = context.ill_formed(
            f.where(), "over.load",
            "cannot overload a member function with ref-qualifier "
            "'{}' with a member function without a ref-qualifier",
            FunctionQualifiers{.ref = ref});
    else
        failed =
            context.ill_formed(f.where(), "over.load",
                               "cannot overload a member function without a "
                               "ref-qualifier with a member function with "
                               "ref-qualifier '{}'",
                               FunctionQualifiers{.ref = theirs});
    context.note(hidden.where(), "previous declaration is here");
    return failed;
}

static Optional<Function> overridden_functions(Function f, Class of,
                                               OwnedArray<Function> &out)
{
    IndexSet<DeclarationIndex> searched;
    return overridden_functions(f, of, out, searched);
}

/* [class.virtual]/8: a pointer or reference to a class, as a covariant
   return type is */
struct ClassIndirection {
    Type to;
    Class class_;
    CvQualifiers own;
};
static Optional<ClassIndirection> class_indirection(Type type)
{
    Optional<Type> to;
    if (auto pointer = type.as_pointer())
        to = pointer->pointee();
    else if (auto reference = type.as_reference())
        to = reference->referred();
    if (!to || !to->as_class())
        return none_value;
    return ClassIndirection{
        .to = *to, .class_ = *to->as_class(), .own = type.qualifiers()};
}

static bool same_indirection(Type a, Type b)
{
    if (a.as_pointer() || b.as_pointer())
        return a.as_pointer() && b.as_pointer();
    return a.as_reference()->is_lvalue() == b.as_reference()->is_lvalue();
}

static void overridden_here(Context &context, Function overridden)
{
    context.note(overridden.where(), "overridden virtual function is here");
}

/* [class.virtual]/8: "The return type of an overriding function shall be
   either identical to the return type of the overridden function or
   covariant with the classes of the functions": clang's messages */
static Checked return_type_overrides(Context &context, Function f, Class of,
                                     Function overridden)
{
    Type mine = f.return_type();
    Type theirs = overridden.return_type();
    /* (a function that is ill-formed for its placeholder, [dcl.spec.auto]/14:
       clang takes any known type for it) */
    bool unknown = theirs.has_placeholder();
    if (unknown && !mine.has_placeholder())
        return done;
    if (!unknown &&
        (mine == theirs || mine.is_dependent() || theirs.is_dependent()))
        return done;
    auto from = class_indirection(mine);
    auto to = class_indirection(theirs);
    Failed failed{};
    if (!from || !to || !same_indirection(mine, theirs)) {
        failed = context.ill_formed(
            f.where(), "class.virtual",
            "virtual function '{}' has a different return type ('{}') than "
            "the function it overrides (which has return type '{}')",
            f.name(), mine, theirs);
        overridden_here(context, overridden);
        return failed;
    }
    /* /8.2, /9: "the class in the return type of D::f is the same as the
       class in the return type of B::f, or is an unambiguous and
       accessible direct or indirect base class"; the class type of D::f
       "shall be complete at the point of declaration of D::f or shall be
       the class type D" */
    if (Declaration(from->class_) != Declaration(to->class_)) {
        /* ([impl.clang]: "the class type D" is any class being defined, so
           one that `of` is nested in; its bases are known) */
        bool being_defined = from->class_.members().encloses(of.members());
        /* ([temp.inst]/1: a specialization, a member class of one) */
        if (!being_defined)
            if (Checked complete =
                    TemplateRules(context).complete(from->class_);
                !complete)
                return complete;
        if (!being_defined && !from->class_.is_defined()) {
            failed = context.ill_formed(
                f.where(), "class.virtual",
                "return type of virtual function '{}' is not covariant with "
                "the return type of the function it overrides ('{}' is "
                "incomplete)",
                f.name(), from->to);
            overridden_here(context, overridden);
            return failed;
        }
        uint32_t count = from->class_.find_base(to->class_).count;
        if (!count) {
            failed = context.ill_formed(
                f.where(), "class.virtual",
                "return type of virtual function '{}' is not covariant with "
                "the return type of the function it overrides ('{}' is not "
                "derived from '{}')",
                f.name(), mine, theirs);
            overridden_here(context, overridden);
            return failed;
        }
        if (count > 1)
            return context.not_yet(f.where(), "class.virtual",
                                   "a covariant return type of an ambiguous "
                                   "base class");
        if (Checked checked = AccessRules(context).base_accessible(
                f.where(), from->class_, to->class_);
            !checked)
            return checked;
    }
    /* /8.3: "both pointers or references have the same cv-qualification
       and the class type in the return type of D::f has the same
       cv-qualification as or less cv-qualification than the class type in
       the return type of B::f" */
    CvQualifiers less = from->to.qualifiers();
    CvQualifiers more = to->to.qualifiers();
    if ((less.const_ && !more.const_) || (less.volatile_ && !more.volatile_)) {
        failed = context.ill_formed(
            f.where(), "class.virtual",
            "return type of virtual function '{}' is not covariant with the "
            "return type of the function it overrides (class type '{}' is "
            "more qualified than class type '{}')",
            f.name(), from->to, to->to);
        overridden_here(context, overridden);
        return failed;
    }
    if (from->own.const_ != to->own.const_ ||
        from->own.volatile_ != to->own.volatile_) {
        failed = context.ill_formed(
            f.where(), "class.virtual",
            "return type of virtual function '{}' is not covariant with the "
            "return type of the function it overrides ('{}' has different "
            "qualifiers than '{}')",
            f.name(), mine, theirs);
        overridden_here(context, overridden);
        return failed;
    }
    return done;
}

/* ... of a function that overrides those of the bases of `of`: what
   it must be to override each */
static Checked overrides(Context &context, Function f, Class of, bool deleted)
{
    OwnedArray<Function> overridden;
    overridden_functions(f, of, overridden);
    for (const Function &each : overridden) {
        /* [class.virtual]/4: "If a virtual function f in some class B is
           marked with the virt-specifier final and in a class D derived
           from B a function D::f overrides B::f, the program is
           ill-formed" */
        if (each.is_final()) {
            Failed failed = context.ill_formed(
                f.where(), "class.virtual",
                "declaration of '{}' overrides a 'final' function", f.name());
            overridden_here(context, each);
            return failed;
        }
        /* /17: "A function with a deleted definition ([dcl.fct.def]) shall
           not override a function that does not have a deleted definition.
           Likewise, a function that does not have a deleted definition shall not
           override a function with a deleted definition." */
        if (each.is_deleted() != deleted) {
            const char *message = "non-deleted function '{}' cannot override "
                                  "a deleted function";
            if (deleted)
                message = "deleted function '{}' cannot override a "
                          "non-deleted function";
            Failed failed = context.ill_formed(f.where(), "class.virtual",
                                               message, f.name());
            overridden_here(context, each);
            return failed;
        }
        /* /18: "A consteval virtual function shall not override a virtual
           function that is not consteval.  A consteval virtual function shall
           not be overridden by a virtual function that is not consteval" */
        bool immediate = f.constexpr_kind() == ConstexprKind::Consteval;
        if (immediate != (each.constexpr_kind() == ConstexprKind::Consteval)) {
            const char *message = "non-consteval function '{}' cannot override "
                                  "a consteval function";
            if (immediate)
                message = "consteval function '{}' cannot override a "
                          "non-consteval function";
            Failed failed = context.ill_formed(f.where(), "class.virtual",
                                               message, f.name());
            overridden_here(context, each);
            return failed;
        }
        if (Checked same = return_type_overrides(context, f, of, each); !same)
            return same;
        /* [ext:gnu_attributes]: the calling convention is the type's */
        if (f.parameters().declared().convention !=
            each.parameters().declared().convention) {
            Failed failed = context.ill_formed(
                f.where(), "class.virtual",
                "virtual function '{}' has different calling convention "
                "attributes than the function it overrides",
                f.name());
            overridden_here(context, each);
            return failed;
        }
    }
    return done;
}

/* [class.virtual]/6: "A virtual function shall not have a trailing
   requires-clause ([dcl.decl])." */
static Checked unconstrained(Context &context, Function f)
{
    if (!f.trailing_requires_clause())
        return done;
    return context.ill_formed(f.where(), "class.virtual",
                              "virtual function cannot have a requires "
                              "clause");
}

/* [class.virtual]/17: "A function with a deleted definition
   ([dcl.fct.def]) shall not override a function that does not have a deleted
   definition. Likewise, a function that does not have a deleted definition
   shall not override a function with a deleted definition."  (A destructor
   that is not user-provided is AllocationRules'.) */
static void overriders_deleted_alike(Context &context, Class of)
{
    for (Declaration member : of.members()) {
        auto f = member.as_function();
        if (!f || !f->is_virtual() ||
            (f->name().is_destructor() && !of.provided_destructor()))
            continue;
        OwnedArray<Function> overridden;
        overridden_functions(*f, of, overridden);
        for (const Function &each : overridden) {
            if (f->is_deleted() == each.is_deleted())
                continue;
            const char *message =
                "non-deleted function '{}' cannot override a deleted function";
            if (f->is_deleted())
                message = "deleted function '{}' cannot override a "
                          "non-deleted function";
            (void)context.ill_formed(f->where(), "class.virtual", message,
                                     f->name());
            overridden_here(context, each);
        }
    }
}

/* [class.virtual]/4, /7: the implicitly-declared destructor of `of`
   overrides a base's that is final */
static void overrides_final_destructor(Context &context, Class of)
{
    if (of.destructor())
        return;
    bool first = true;
    for (BaseClass base : of.bases()) {
        auto destructor = base.base.destructor();
        if (!destructor || !destructor->is_virtual() || !destructor->is_final())
            continue;
        (void)context.ill_formed(
            of.where(), "class.virtual",
            "declaration of '~{}' overrides a 'final' function",
            Declaration(of).name());
        if (first)
            context.note(of.where(),
                         "while declaring the implicit destructor for '{}'",
                         Type::of_class(of));
        first = false;
        overridden_here(context, *destructor);
    }
}

/* [class.virtual]/2: "if a virtual member function of a base class subobject
   has more than one final overrider, the program is ill-formed": those of
   the subobject `at` of `of` */
static void one_final_overrider(Context &context, Class of,
                                const SubobjectPlace &at)
{
    for (BaseClass base : at.of.bases())
        if (!base.virtual_ && base.base.is_polymorphic())
            one_final_overrider(context, of, base_place(at, base));
    OwnedArray<VirtualMember> members;
    virtual_members(at, members);
    for (const VirtualMember &member : members) {
        if (member.destructor)
            continue;
        OwnedArray<VirtualMember> overriders;
        final_overriders(of, member, overriders);
        if (overriders.size() < 2)
            continue;
        Declaration function(*member.function);
        (void)context.ill_formed(of.where(), "class.virtual",
                                 "virtual function '{}' has more than one "
                                 "final overrider in '{}'",
                                 function, Type::of_class(of));
        overridden_here(context, *member.function);
        for (const VirtualMember &each : overriders)
            context.note(each.function->where(),
                         "final overrider of '{}' in '{}'", function,
                         Type::of_class(each.at.of));
    }
}

/* whether a class of `bases` declares a virtual assignment operator that one
   of `of` takes the parameter of, each class asked once */
static bool inherits_virtual_assignment(Class of, Class derived,
                                        IndexSet<DeclarationIndex> &asked)
{
    Name name = Name::operator_of(PreprocessingOpOrPunc::Equal);
    for (BaseClass base : derived.bases()) {
        if (!base.base.is_polymorphic() || !asked.insert(base.base.index()))
            continue;
        for (Declaration d : LookupResult::in(base.base.members(), name))
            if (auto f = d.as_function();
                f && f->is_virtual() && copy_member(*f, of))
                return true;
        if (inherits_virtual_assignment(of, base.base, asked))
            return true;
    }
    return false;
}

/* [class.copy.assign]/2: an implicit assignment operator of `of` that
   overrides a virtual one of a base class is virtual ([class.virtual]/2):
   declared now, for its place in the virtual table */
static void implicit_overriders(Context &context, Class of)
{
    IndexSet<DeclarationIndex> asked;
    if (!inherits_virtual_assignment(of, of, asked))
        return;
    SpecialMemberRules(context).declare_copies(of);
    ScratchFrame<Function> overriders(context.scratch);
    Name name = Name::operator_of(PreprocessingOpOrPunc::Equal);
    for (Declaration own : LookupResult::in(of.members(), name))
        if (auto made = own.as_function();
            made && made->is_implicit() &&
            VirtualFunctionRules::overrides_any(*made, of))
            overriders.append(*made);
    if (overriders.empty())
        return;
    for (Function made : overriders) {
        /* (reported: the class is complete all the same) */
        (void)overrides(context, made, of, made.is_deleted());
        made.mark_virtual(context, of, false, false);
    }
    context.virtual_assignments_declared(of);
}

void VirtualFunctionRules::completed(Class of)
{
    if (!of.is_polymorphic() || of.bases().empty())
        return;
    overriders_deleted_alike(context, of);
    if (of.is_pattern())
        return;
    implicit_overriders(context, of);
    overrides_final_destructor(context, of);
    /* (two overriders of one function: along two paths to a virtual base) */
    if (of.bases().size() > 1)
        for (BaseClass base : of.virtual_bases())
            if (base.base.is_polymorphic())
                one_final_overrider(context, of,
                                    {.of = base.base, .in = base.base});
}

Checked VirtualFunctionRules::static_overrides_none(Function f, Class of)
{
    OwnedArray<Function> overridden;
    /* (a template's is declared by its instantiations) */
    if (!of.is_pattern())
        overridden_functions(f, of, overridden);
    if (overridden.empty())
        return done;
    Failed failed = context.ill_formed(f.where(), "class.virtual",
                                       "'static' member function '{}' "
                                       "overrides a virtual function in a "
                                       "base class",
                                       f.name());
    for (const Function &each : overridden)
        overridden_here(context, each);
    return failed;
}

/* [except.spec]/4: "If a virtual function has a non-throwing exception
   specification, all declarations, including the definition, of any
   function that overrides that virtual function in any derived class shall
   have a non-throwing exception specification, unless the overriding
   function is defined as deleted."  Clang's message; one that overrides
   functions of several bases is reported for each */
static Checked no_laxer(Context &context, Location at,
                        const OwnedArray<Function> &overridden)
{
    Checked result = done;
    for (const Function &each : overridden) {
        if (Checked known = TemplateRules(context).exception_needed(each);
            !known)
            return known;
        /* (GNU's nothrow is of the calls, no exception specification) */
        if (each.symbol_attributes().nothrow || !non_throwing(each))
            continue;
        result = context.ill_formed(at, "except.spec",
                                    "exception specification of overriding "
                                    "function is more lax than base version");
        overridden_here(context, each);
    }
    return result;
}

Checked VirtualFunctionRules::exceptions_no_laxer(Class of)
{
    if (!of.is_polymorphic() || of.bases().empty())
        return done;
    Checked result = done;
    for (Declaration member : of.members()) {
        auto f = member.as_function();
        if (!f || !f->is_virtual() || f->is_deleted())
            continue;
        if (Checked known = TemplateRules(context).exception_needed(*f); !known)
            return known;
        /* (one not known was reported, or depends on a template's
           parameters) */
        if (f->parameters().exception_state() != ExceptionState::Known ||
            non_throwing(*f))
            continue;
        OwnedArray<Function> overridden;
        overridden_functions(*f, of, overridden);
        if (Checked checked = no_laxer(context, f->where(), overridden);
            !checked)
            result = checked;
    }
    /* [class.dtor]/13: the implicit destructor overrides them too */
    if (of.destructor() || !destruction_throws(of))
        return result;
    OwnedArray<Function> overridden;
    for (BaseClass base : of.bases())
        if (auto destructor = base.base.destructor();
            destructor && destructor->is_virtual())
            overridden.append(*destructor);
    if (Checked checked = no_laxer(context, of.where(), overridden); !checked)
        return checked;
    return result;
}

void VirtualFunctionRules::nested_exceptions_no_laxer(Class of)
{
    for (Declaration member : of.members())
        if (auto inner = member.as_class();
            inner && inner->is_defined() && inner->scope() == of.members())
            nested_exceptions_no_laxer(*inner);
    (void)exceptions_no_laxer(of);
}

Checked VirtualFunctionRules::instantiated(Function f, Class of,
                                           Function pattern)
{
    f.mark_virtual_written(context, pattern.is_virtual_written(),
                           pattern.is_override_written());
    OwnedArray<Function> overridden;
    if (auto hidden = overridden_functions(f, of, overridden))
        return hides_by_ref_qualifier(context, f, *hidden);
    /* (`pattern` may be virtual only because what it is marked with makes it
       an overrider: undecided until here) */
    if (overridden.empty()) {
        const char *marked = "";
        if (pattern.is_override_written())
            marked = "override";
        else if (pattern.is_final())
            marked = "final";
        if (pattern.is_override_written() && pattern.is_virtual_written())
            return context.ill_formed(f.where(), "class.virtual",
                                      "'{}' marked 'override' but does not "
                                      "override any member functions",
                                      f.name());
        if (!pattern.is_virtual_written() && *marked)
            return context.ill_formed(f.where(), "class.virtual",
                                      "only virtual member functions can be "
                                      "marked '{}'",
                                      marked);
        if (!pattern.is_virtual_written() && pattern.is_pure())
            return context.ill_formed(f.where(), "class.abstract",
                                      "'{}' is not virtual and cannot be "
                                      "declared pure",
                                      f.name());
        if (!pattern.is_virtual_written())
            return done;
    }
    if (Checked checked = unconstrained(context, pattern); !checked)
        return checked;
    if (Checked checked = overrides(context, f, of, pattern.is_deleted());
        !checked)
        return checked;
    f.mark_virtual(context, of, pattern.is_final(), pattern.is_pure());
    return done;
}

bool VirtualFunctionRules::overrides_any(Function f, Class of)
{
    OwnedArray<Function> overridden;
    overridden_functions(f, of, overridden);
    return !overridden.empty();
}

Checked VirtualFunctionRules::declared(SyntaxElement id, Function f, Class of,
                                       const VirtualSpecifiers &virtuals)
{
    f.mark_virtual_written(context, static_cast<bool>(virtuals.virtual_),
                           static_cast<bool>(virtuals.override_));
    OwnedArray<Function> overridden;
    if (auto hidden = overridden_functions(f, of, overridden))
        return hides_by_ref_qualifier(context, f, *hidden);
    /* [class.virtual]/2: "then Derived::vf overrides Base::vf" and is
       virtual whether or not it is so declared ([temp.dep]/3: a function
       of a dependent base is found where the class is instantiated, and one
       of the type `f` has there) */
    bool dependent =
        of.dependent_base_count() != 0 || f.return_type().is_dependent();
    for (Parameter parameter : f.parameters())
        dependent = dependent || parameter.type.is_dependent();
    bool marked = virtuals.override_ || virtuals.final_ || virtuals.pure;
    bool virtual_ =
        virtuals.virtual_ || !overridden.empty() || (dependent && marked);
    /* [class.virtual]/5: "If a virtual function is marked with the
       virt-specifier override and does not override a member function of
       a base class, the program is ill-formed"; clang's messages (of a
       function not virtual, at the virt-specifier) */
    if (virtuals.override_ && !virtual_)
        return context.ill_formed(virtuals.override_, "class.virtual",
                                  "only virtual member functions can be "
                                  "marked 'override'");
    if (virtuals.final_ && !virtual_)
        return context.ill_formed(virtuals.final_, "class.virtual",
                                  "only virtual member functions can be "
                                  "marked 'final'");
    if (virtuals.override_ && overridden.empty() && !dependent)
        return context.ill_formed(id, "class.virtual",
                                  "'{}' marked 'override' but does not "
                                  "override any member functions",
                                  f.name());
    /* [class.abstract]/2: "A virtual function is specified as a pure
       virtual function by using a pure-specifier in the function
       declaration in the class definition" */
    if (virtuals.pure && !virtual_)
        return context.ill_formed(id, "class.abstract",
                                  "'{}' is not virtual and cannot be "
                                  "declared pure",
                                  f.name());
    if (!virtual_)
        return done;
    if (Checked checked = unconstrained(context, f); !checked)
        return checked;
    /* (one that is virtual as an overrider has the wrong return type; what
       overrides this one is checked against it all the same) */
    if (f.declared_return_type().has_placeholder() && virtuals.virtual_) {
        f.mark_virtual(context, of, static_cast<bool>(virtuals.final_),
                       static_cast<bool>(virtuals.pure));
        return context.ill_formed(id, "dcl.spec.auto",
                                  "function with deduced return type cannot "
                                  "be virtual");
    }
    if (Checked checked = overrides(context, f, of, virtuals.deleted_body);
        !checked)
        return checked;
    f.mark_virtual(context, of, static_cast<bool>(virtuals.final_),
                   static_cast<bool>(virtuals.pure));
    return done;
}

} // namespace cplusplus::sema

} // extern "C++"
