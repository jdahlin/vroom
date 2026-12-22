/*
 * abstract-classes.h: [class.abstract] where a type may not be an abstract
 * class (doc/PLAN-sema2.md): the objects, members, array elements and
 * function definitions that declare one.  An object an expression makes is
 * InitializationRules::object_made's.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* what is of the type, in clang's words */
enum class AbstractUse : uint8_t {
    ArrayElement,
    DataMember,
    Parameter,
    Return,
    Variable,
};

/* [class.abstract]/2, Note 3: "no objects of an abstract class can be
   created except as subobjects of a class derived from it": the complete
   abstract class that `type` is, or is an array of */
Optional<Class> abstract_class(Type type);

/* an error at `at` where `type` is one (a dependent type is judged in each
   specialization) */
Checked not_abstract(Context &context, Location at, Type type, AbstractUse use);

} // namespace cplusplus::sema2
