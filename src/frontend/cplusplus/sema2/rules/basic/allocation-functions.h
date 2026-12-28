/*
 * allocation-functions.h: [basic.stc.dynamic] the allocation and
 * deallocation functions: their declarations' rules, the global ones every
 * translation unit has, and their lookup.
 */
#pragma once

#include "usual-deallocation.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

class AllocationRules
{
  public:
    explicit AllocationRules(Context &context) : context(context)
    {
    }
    /* [basic.stc.dynamic.allocation]/1, [basic.stc.dynamic.deallocation]:
       what a declaration of `name` in the current scope must be (`static_`:
       declared static, which a member always is) */
    Checked declaration(SyntaxElement id, Name name, Type returns,
                        ParameterList parameters, bool static_,
                        SyntaxElement inline_ = {});
    Checked implicit_exception(SyntaxElement id, Name name,
                               ParameterList parameters);
    /* [replacement.functions]/2: `declared`, just declared, may be a
       replaceable function, which its handle then says */
    void recognize(Function declared);
    /* [basic.stc.dynamic]/2: the implicitly declared global functions
       (those with std::align_val_t once it is declared) */
    void implicit_declarations(Location at);
    /* [impl.clang]: std::align_val_t, "implicitly declared" with the
       aligned functions where a new-expression needs it and the program has
       not declared it */
    void declare_alignment(Location at);
    /* [expr.new]/12, [expr.delete]/9: the functions `name` finds in the
       scope of class `c`, when it has one and one is found, else in the
       global scope */
    struct Found {
        LookupResult functions;
        bool in_class = false;
    };
    /* (`is_usual`: only the usual deallocation functions are looked for) */
    Analysed<Found> lookup(Name name, Optional<Class> c, Location at,
                           bool is_usual = false);
    /* [expr.delete]/9-/10: the usual deallocation function that destroys
       storage of an object of class `c` (or an array of them), or of no
       class type */
    struct Deallocated {
        Optional<Class> of;
        /* its complete type has new-extended alignment */
        bool aligned = false;
        bool array = false;
        /* a global function is told the size ([expr.delete]/10 leaves the
           choice open: clang's) */
        bool sized = false;
        bool destroying = false;
    };
    Analysed<Function> usual(Deallocated of, Location at);
    /* [class.dtor]/16: chosen and recorded for the virtual destructor of
       `c`: a user-provided one's, defined at `at`; a defaulted one's, or an
       implicit one's, which a failure deletes (/7) */
    Checked destructor_deallocation(Class c, Location at);
    void defaulted_destructor_deallocation(Class c);
    /* ... of a class that is complete now, unless its destructor is
       user-provided */
    void completed_class_deallocation(Class c);
    /* [expr.new]/15: "array allocation overhead", [abi:array-cookies]: the
       count is kept for an element class with a non-trivial destructor, or
       whose own usual operator delete[] takes a size */
    bool array_cookie(Type element);
    /* [basic.align]/3: new-extended alignment: more than
       __STDCPP_DEFAULT_NEW_ALIGNMENT__ */
    bool new_extended(Type type) const;

  private:
    Failed dependent_first_parameter(SyntaxElement id, Name name,
                                     bool destroying, Type wanted);
    /* (chosen and usable, not yet instantiated) */
    Analysed<Function> selected(Deallocated of, Location at);
    /* [impl.clang], Microsoft's ABI: an array's too */
    void array_for_destructor(Class c, Location at);
    void declared_destructor_deallocation(Class c);
    Analysed<DestructorDeallocation> for_destructor(Class c, Location at);
    void implicit_declaration(Location at, Name name,
                              CheckedSpan<const Type> parameters);
    Context &context;
};

} // namespace cplusplus::sema2
