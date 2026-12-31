/*
 * builtin-signatures.h: [impl.clang] the signature a call of a
 * custom-checked builtin has, by the types of its arguments: what clang's
 * SemaChecking.cpp accepts of each.  The call is then one of a function of
 * that signature (builtin-call.cpp).
 */
#pragma once

namespace cplusplus::sema
{

class BuiltinSignatures
{
  public:
    BuiltinSignatures(Context &context, const BuiltinDescriptor &builtin,
                      Location place, const ScratchFrame<Expression> &arguments,
                      ScratchFrame<Type> &parameters)
        : context(context), builtin(builtin), place(place),
          arguments(arguments), parameters(parameters)
    {
    }
    /* the result's type; each argument's parameter type is appended to
       `parameters` */
    Analysed<Type> signature();
    /* the va_list parameters of the first `lists` arguments, no more */
    Checked argument_lists(uint32_t lists);

  private:
    /* the type of argument `i` once passed: an array's or a function's
       pointer ([conv.array], [conv.func]), no cv-qualifiers */
    Type passed(uint32_t i) const;
    /* what a pointer argument points to */
    Analysed<Type> pointee(uint32_t i, const char *wanted);
    Failed wrong(uint32_t i, const char *wanted);
    Failed not_yet(const char *what);
    /* the argument is an integer: `is_unsigned`, one without a sign; the
       _BitInt, __int128 and other types not computed with refuse */
    Analysed<Type> integer(uint32_t i, bool is_unsigned);
    /* ... which an object of class type converts to ([conv]/5) */
    Analysed<Type> converted_integer(uint32_t i, bool is_unsigned);
    Analysed<Type> floating(uint32_t i);
    /* the value of argument `i`, which shall be a constant expression */
    Analysed<uint64_t> constant(uint32_t i);

    Analysed<Type> overflow();
    Analysed<Type> bit_count();
    Analysed<Type> bit_function();
    Analysed<Type> classification();
    Analysed<Type> comparison();
    Analysed<Type> alignment();
    Analysed<Type> assume_aligned();
    Analysed<Type> object_pointer();
    Analysed<Type> relocation();
    Analysed<Type> lifetime_query();
    Analysed<Type> virtual_table_pointer();
    Analysed<Type> argument_list();
    /* (atomic-builtins.cpp) */
    Analysed<Type> atomic();
    Analysed<Type> sync();
    Analysed<Type> atomic_pointee();
    Analysed<Type> atomic_object();
    Analysed<Type> c11_object();
    Checked atomic_operand_type(Type value, Type object);
    Checked complete_element(Type element);
    bool atomic_floating(Type type) const;
    Checked pass_order(uint32_t i);

    Context &context;
    const BuiltinDescriptor &builtin;
    Location place;
    const ScratchFrame<Expression> &arguments;
    ScratchFrame<Type> &parameters;
    /* (an atomic builtin's: set by atomic()) */
    frontend::AtomicOperation operation = {};
};

} // namespace cplusplus::sema
