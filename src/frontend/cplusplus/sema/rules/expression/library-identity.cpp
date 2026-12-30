/*
 * library-identity.cpp: [impl.clang] the functions of the C++ library that
 * clang knows as builtins: std::move, move_if_noexcept, forward,
 * forward_like, as_const, addressof and __addressof are their argument, not
 * a call.
 */
module;

#include <stddef.h>
#include <string_view>

module cplusplus;

import :internal;
import :context;
import :rules_expression;

extern "C++" {

namespace cplusplus::sema
{

/* `region` is the namespace std, or an inline one of it (libc++'s
   std::__1) */
static bool in_std(Optional<Declaration> region, Name std_)
{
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

/* (t1.get() of one is spelled here as its conversion to T&) */
bool ExpressionRules::is_reference_wrapper(Class c) const
{
    auto specialization = c.specialization();
    if (!specialization)
        return false;
    size_t length = 0;
    const char *spelled = context.spelling(Declaration(c).name(), &length);
    return std::string_view(spelled, length) == "reference_wrapper" &&
           in_std(specialization->of().scope().owner(),
                  context.library_names().std_);
}

/* whether `f` is one of those (clang: "Unrelated move functions are not the
   builtin", std::move of two parameters) */
bool ExpressionRules::is_library_identity(Context &context, Function f)
{
    if (!f.specialization() || f.parameters().size() != 1)
        return false;
    /* (one that returns an object, as libc++ 3.1's move of its emulated
       rvalue reference: an ordinary function) */
    if (!f.return_type().as_reference() && !f.return_type().as_pointer())
        return false;
    const Context::LibraryNames &names = context.library_names();
    Name name = f.name();
    bool one = name == names.addressof_ || name == names.addressof2 ||
               name == names.forward || name == names.move ||
               name == names.move_if_noexcept || name == names.forward_like ||
               name == names.as_const;
    return one && in_std(f.specialization()->of().scope().owner(), names.std_);
}

/* [impl.clang]: a reference (or pointer) to T from one to U, "where T and U only differ in
   qualification" */
bool ExpressionRules::library_identity_signature(Function f)
{
    const Context::LibraryNames &names = context.library_names();
    auto parameter = (*f.parameters().begin()).type.as_reference();
    auto to = f.return_type().as_reference();
    auto pointer = f.return_type().as_pointer();
    if (!parameter)
        return false;
    Type from = parameter->referred().unqualified();
    if (f.name() == names.addressof_ || f.name() == names.addressof2)
        return pointer && pointer->pointee().unqualified() == from;
    return to && to->referred().unqualified() == from;
}

/* the value of a call of `f` with `argument`, its parameter's initializer,
   when it is one of those */
Optional<Expression> ExpressionRules::library_identity(Location place,
                                                       Function f,
                                                       Expression argument)
{
    if (!is_library_identity(context, f))
        return none_value;
    const Context::LibraryNames &names = context.library_names();
    Name name = f.name();
    bool address = name == names.addressof_ || name == names.addressof2;
    bool forward = name == names.forward;
    ParameterList parameters = f.parameters();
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

Failed ExpressionRules::library_identity_addressed(Context &context,
                                                   Location at)
{
    return context.ill_formed(
        at, "namespace.std",
        "taking address of non-addressable standard library function");
}

} // namespace cplusplus::sema

} // extern "C++"
