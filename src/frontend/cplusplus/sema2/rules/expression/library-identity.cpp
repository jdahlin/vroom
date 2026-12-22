/*
 * library-identity.cpp: [impl.clang] the functions of the C++ library that
 * clang knows as builtins: std::move, move_if_noexcept, forward,
 * forward_like, as_const, addressof and __addressof are their argument, not
 * a call.
 */
#include "../../context/expression-nodes.h"
#include "expressions.h"

namespace cplusplus::sema2
{

/* `f` is a member of the namespace std, or of an inline one of it
   (libc++'s std::__1) */
static bool in_std(Function f, Name std_)
{
    Optional<Declaration> region = f.specialization()->of().scope().owner();
    while (region) {
        auto n = region->as_namespace();
        if (!n)
            return false;
        if (!n->is_inline())
            return n->name() == std_ && n->scope().is_global();
        region = n->scope().owner();
    }
    return false;
}

/* the value of a call of `f` with `argument`, its parameter's initializer,
   when it is one of those (clang: "Unrelated move functions are not the
   builtin", std::move of two parameters) */
Optional<Expression> ExpressionRules::library_identity(Location place,
                                                       Function f,
                                                       Expression argument)
{
    if (!f.specialization())
        return none_value;
    const Context::LibraryNames &names = context.library_names();
    Name name = f.name();
    bool address = name == names.addressof_ || name == names.addressof2;
    bool forward = name == names.forward;
    if (!address && !forward && name != names.move &&
        name != names.move_if_noexcept && name != names.forward_like &&
        name != names.as_const)
        return none_value;
    ParameterList parameters = f.parameters();
    if (parameters.size() != 1 || !in_std(f, names.std_))
        return none_value;
    auto parameter = (*parameters.begin()).type.as_reference();
    if (!parameter || argument.is_prvalue())
        return none_value;
    if (address) {
        Expression object = new (context) AddressOf(place, argument);
        if (object.type() == f.return_type())
            return object;
        return none_value;
    }
    auto to = f.return_type().as_reference();
    if (!to)
        return none_value;
    /* std::forward<T &> of an rvalue: the function is called, whose
       definition diagnoses it ([forward]/3) */
    if (forward && to->is_lvalue() && !parameter->is_lvalue())
        return none_value;
    return glvalue_cast(place, *to, argument, ConversionKind::Identity,
                        WrittenCast::Implicit);
}

} // namespace cplusplus::sema2
