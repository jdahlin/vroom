/*
 * atomic-type.cpp: [ext:clang_atomic] the clang-atomic-type-specifier and
 * C's _Atomic qualifier ([impl.clang]: C23 6.7.3.5/3 says "The type name in
 * an atomic type specifier shall not refer to an array type, a function
 * type, an atomic type, or a qualified type", and clang's trivially copyable
 * classes).
 */
module;

module cplusplus;

import :internal;
import :rules_declaration;
import :rules_class;
import :rules_template;

extern "C++" {

namespace cplusplus::sema2
{

Analysed<Optional<const char *>> atomic_value_fault(Context &context,
                                                    Type value)
{
    using Fault = Optional<const char *>;
    if (value.as_array())
        return Fault("_Atomic cannot be applied to array type '{}'");
    if (value.as_function_type())
        return Fault("_Atomic cannot be applied to function type '{}'");
    if (value.as_reference())
        return Fault("_Atomic cannot be applied to reference type '{}'");
    if (value.as_atomic())
        return Fault("_Atomic cannot be applied to atomic type '{}'");
    if (value.qualifiers().any())
        return Fault("_Atomic cannot be applied to qualified type '{}'");
    if (value.is_dependent())
        return Fault();
    if (is_bit_int(value.representation()))
        return Fault("_Atomic cannot be applied to integer type '{}'");
    if (value.as_class())
        if (Checked made = TemplateRules(context).complete(value); !made)
            return made.failure();
    if (!value.is_complete())
        return Fault("_Atomic cannot be applied to incomplete type '{}'");
    if (auto c = value.as_class())
        if (!SpecialMemberRules(context).is_trivially_copyable(*c))
            return Fault("_Atomic cannot be applied to type '{}' which is not "
                         "trivially copyable");
    return Fault();
}

/* _Atomic(`value`), or the error of it at `written` */
Analysed<Type> DeclarationRules::atomic_type(SyntaxElement written, Type value)
{
    auto fault = atomic_value_fault(context, value);
    if (!fault)
        return fault.failure();
    if (*fault)
        return context.ill_formed(written, "ext:clang_atomic", **fault, value);
    return context.atomic_of(value);
}

/* the clang-atomic-type-specifier: _Atomic ( type-id ) */
Analysed<Type>
DeclarationRules::atomic_specifier(ClangAtomicTypeSpecifier written)
{
    auto value = only_type_id(written.type_id());
    if (!value)
        return value;
    return atomic_type(written, *value);
}

/* C's _Atomic qualifier among the specifiers: the type they name made
   atomic, its cv-qualifiers the atomic type's; of one already atomic it
   says nothing */
Analysed<Type> DeclarationRules::atomic_qualified(SyntaxElement written,
                                                  Type type)
{
    if (type.as_atomic())
        return type;
    if (type.as_reference())
        return context.ill_formed(written, "ext:clang_atomic",
                                  "'_Atomic' qualifier may not be applied to "
                                  "a reference");
    /* (what is deduced is not checked before it is known) */
    if (type.is_placeholder())
        return context.qualified(context.atomic_of(type.unqualified()),
                                 type.qualifiers());
    CvQualifiers cv = type.qualifiers();
    Type value = type;
    if (!type.as_array())
        value = type.unqualified();
    auto made = atomic_type(written, value);
    if (!made)
        return made;
    return made->qualified(cv);
}

} // namespace cplusplus::sema2

} // extern "C++"
