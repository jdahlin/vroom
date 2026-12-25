/*
 * conversion-functions.cpp: [class.conv.fct] Conversion functions, their
 * declarations.
 *
 *     conversion-function-id:
 *         operator conversion-type-id
 *     conversion-type-id:
 *         type-specifier-seq conversion-declarator_opt
 *     conversion-declarator:
 *         ptr-operator conversion-declarator_opt
 *
 * A class's are declared by one name (Name::conversion_function), told
 * apart by the types they convert to, their return types.  Which one
 * converts an object is overload resolution's (user-conversion.h).
 */
#include "../declaration/declarations.h"
#include "../../context/restore.h"
#include "conversion-functions.h"

namespace cplusplus::sema2
{

/* [class.conv.fct]/1: the function "specifies a conversion from X to the
   type specified by the conversion-type-id.  Such functions are called
   conversion functions" */
Analysed<Type>
ConversionFunctionRules::conversion_type(ConversionFunctionId written)
{
    Restore<DeclaratorOf> of(rules.declarator_of, DeclaratorOf::Other);
    Restore<bool> qualified(rules.qualified_declarator, false);
    /* [impl.clang]: `operator T::R` takes T::R as a type wherever it is
       written */
    Restore<bool> implied(context.typename_implied, true);
    ScratchFrame<SyntaxElement> operators(context.scratch);
    TypeSpecifierSeq specifiers =
        syntax::conversion_type_parts(written, &operators);
    DeclSpecifiers allowed{.placeholder_allowed = true};
    if (Checked checked = rules.defines_no_type(specifiers, "a type specifier");
        !checked) {
        /* ([impl.clang]: a class defined there is declared all the same) */
        if (ClassSpecifier::accepts(syntax::type_definition(specifiers).kind()))
            (void)rules.decl_specifier_seq(specifiers, true, allowed);
        return checked.failure();
    }
    auto type = rules.decl_specifier_seq(specifiers, true, allowed);
    if (!type)
        return type;
    bool composed = false;
    for (SyntaxElement op : operators) {
        type = rules.ptr_operator(syntax::PtrOperator(op), *type, composed);
        if (!type)
            return type;
        composed = true;
    }
    return type;
}

/* /1: "A member function of a class X having no parameters with a name of
   the form conversion-function-id"; /3: "The conversion-type-id shall not
   represent a function type nor an array type."  clang's words */
Analysed<Type> ConversionFunctionRules::conversion_function(
    ConversionFunctionId written, Type type, FunctionParameters parameters)
{
    Scope around = context.scope().outside_template_parameters();
    auto owner = around.owner();
    if (!owner || !owner->as_class())
        return context.ill_formed(written, "class.conv.fct",
                                  "conversion function must be a non-static "
                                  "member function");
    if (parameters.count)
        return context.ill_formed(written, "class.conv.fct",
                                  "conversion function cannot have any "
                                  "parameters");
    if (parameters.variadic)
        return context.ill_formed(written, "class.conv.fct",
                                  "conversion function cannot be variadic");
    if (type.as_array())
        return context.ill_formed(written, "class.conv.fct",
                                  "conversion function cannot convert to an "
                                  "array type");
    if (type.as_function_type())
        return context.ill_formed(written, "class.conv.fct",
                                  "conversion function cannot convert to a "
                                  "function type");
    /* /6: "A conversion function template shall not have a deduced return
       type ([dcl.spec.auto])." */
    if (type.has_placeholder() && context.scope().is_template_parameters() &&
        !rules.qualified_declarator)
        return context.ill_formed(written, "class.conv.fct",
                                  "'auto' not allowed in declaration of "
                                  "conversion function template");
    return type;
}

/* /1: "A decl-specifier in the decl-specifier-seq of a conversion function
   (if any) shall be neither a defining-type-specifier nor static" */
Checked
ConversionFunctionRules::conversion_specifiers(const DeclSpecifiers &specifiers,
                                               SyntaxElement id)
{
    if (specifiers.storage.kind == StorageClass::Static)
        return context.ill_formed(id, "class.conv.fct",
                                  "conversion function must be a non-static "
                                  "member function");
    if (specifiers.only_qualifiers)
        return context.ill_formed(id, "class.conv.fct",
                                  "cannot specify any part of a return type in "
                                  "the declaration of a conversion function; "
                                  "put the complete type after 'operator'");
    if (!specifiers.typeless)
        return context.ill_formed(id, "class.conv.fct",
                                  "conversion function cannot have a return "
                                  "type");
    return done;
}

} // namespace cplusplus::sema2
