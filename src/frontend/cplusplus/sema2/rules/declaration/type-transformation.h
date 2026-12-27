/*
 * type-transformation.h: [ext:clang_type_traits] clang's type
 * transformations ("Type Trait Primitives"), with which libc++ and
 * libstdc++ spell the transformations of <type_traits> ([meta.trans]): a
 * keyword and a parenthesized type-id, a type-specifier
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

class TypeTransformationRules
{
  public:
    explicit TypeTransformationRules(Context &context) : context(context)
    {
    }
    /* the type a transformation as written denotes */
    Analysed<Type> written(ClangTypeTransformation written);
    /* `which` of `operand`, written at `at`: a dependent type of a
       dependent one */
    Analysed<Type> transformed(Location at, TypeTransformation which,
                               Type operand);
    /* that `which` accepts the dependent `type`, asked where it is
       instantiated ([temp.deduct]/8: a substitution failure in a
       signature) */
    void check_later(TypeTransformation which, Type type);

  private:
    Type without(Type type, CvQualifiers removed);
    Analysed<Type> with_signedness(Location at, Type type, bool to_signed);
    Context &context;
};

} // namespace cplusplus::sema2
