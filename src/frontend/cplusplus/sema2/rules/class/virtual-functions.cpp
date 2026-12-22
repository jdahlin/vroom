/*
 * virtual-functions.cpp: [class.virtual] virtual functions: which member
 * functions are virtual, which they override, and the rules of
 * overriding; their slots in the class's virtual table
 * ([abi:vtable-components]).
 */
#include "../declaration/declarations.h"
#include <ranges>

namespace cplusplus::sema2
{

void DeclarationRules::virt_specifiers(SyntaxElement seq,
                                       VirtualSpecifiers &out)
{
    if (!seq)
        return;
    syntax::VirtSpecifierWords words = syntax::virt_specifier_words(seq);
    for (SyntaxElement word : std::views::take(words.words, words.count)) {
        if (context.spells(word, "override"))
            out.override_ = word;
        else if (context.spells(word, "final"))
            out.final_ = word;
    }
}

/* [class.virtual]/2: "If a virtual member function vf is declared in a
   class Base and in a class Derived, derived directly or indirectly from
   Base, a member function vf with the same name, parameter-type-list,
   cv-qualification, and ref-qualifier (or absence of same) as Base::vf is
   declared, then Derived::vf overrides Base::vf"; [class.dtor]/13: a
   destructor overrides a base's virtual destructor.  Searched along the
   primary bases, where every virtual function of a base is (sema2
   refuses a polymorphic base after the first) */
static Optional<Function> overridden_function(Context &context, Function f,
                                              Class of)
{
    for (Optional<Class> base = of.primary_base(); base;
         base = base->primary_base()) {
        if (f.name().is_destructor()) {
            Optional<Function> destructor = base->destructor();
            if (destructor && destructor->is_virtual())
                return destructor;
            continue;
        }
        for (Declaration d : context.lookup_in(base->members(), f.name())) {
            auto candidate = d.as_function();
            if (!candidate || !candidate->is_virtual() ||
                !(candidate->parameters() == f.parameters()))
                continue;
            CvQualifiers a = candidate->object_qualifiers();
            CvQualifiers b = f.object_qualifiers();
            if (a.const_ == b.const_ && a.volatile_ == b.volatile_)
                return candidate;
        }
    }
    return none_value;
}

Checked DeclarationRules::virtual_function(SyntaxElement id, Function f,
                                           Class of, VirtualSpecifiers virtuals)
{
    /* (a polymorphic base after the first needs a virtual table of its
       own in the class's: [abi:vtable-components], secondary tables) */
    bool first = true;
    for (BaseClass base : of.bases()) {
        if (!first && base.base.is_polymorphic())
            return context.not_yet(id, "class.virtual",
                                   "a polymorphic base class after the "
                                   "first");
        first = false;
    }
    Optional<Function> overridden = overridden_function(context, f, of);
    /* [class.virtual]/2: "then Derived::vf overrides Base::vf" and is
       virtual whether or not it is so declared */
    bool virtual_ = virtuals.virtual_ || overridden;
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
    if (virtuals.override_ && !overridden)
        return context.ill_formed(id, "class.virtual",
                                  "'{}' marked 'override' but does not "
                                  "override any member functions",
                                  f.name());
    if (!virtual_)
        return done;
    if (overridden) {
        /* [class.virtual]/4: "If a virtual function f in some class B is
           marked with the virt-specifier final and in a class D derived
           from B a function D::f overrides B::f, the program is
           ill-formed" */
        if (overridden->is_final()) {
            Failed failed = context.ill_formed(
                id, "class.virtual",
                "declaration of '{}' overrides a 'final' function", f.name());
            context.note(overridden->where(),
                         "overridden virtual function is here");
            return failed;
        }
        /* [class.virtual]/8: "The return type of an overriding function
           shall be either identical to the return type of the overridden
           function or covariant with the classes of the functions" */
        if (f.declared_return_type().has_placeholder())
            return context.ill_formed(id, "dcl.spec.auto",
                                      "function with deduced return type "
                                      "cannot be virtual");
        Type mine = f.return_type();
        Type theirs = overridden->return_type();
        if (!(mine == theirs)) {
            bool indirect = (mine.as_pointer() && theirs.as_pointer()) ||
                            (mine.as_reference() && theirs.as_reference());
            if (indirect)
                return context.not_yet(id, "class.virtual",
                                       "a covariant return type");
            Failed failed = context.ill_formed(
                id, "class.virtual",
                "virtual function '{}' has a different return type ('{}') "
                "than the function it overrides (which has return type "
                "'{}')",
                f.name(), mine, theirs);
            context.note(overridden->where(),
                         "overridden virtual function is here");
            return failed;
        }
        f.mark_virtual(context, of, overridden->vtable_slot(),
                       static_cast<bool>(virtuals.final_));
        return done;
    }
    f.mark_virtual(context, of, none_value, static_cast<bool>(virtuals.final_));
    return done;
}

} // namespace cplusplus::sema2
