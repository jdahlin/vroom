/*
 * written-signature.h: [ext:clang_predefined_names] a function's
 * declaration read back from its syntax, for the text clang prints.
 */
#pragma once

#include "context.h"

namespace cplusplus::sema2
{

/* [impl.clang] the types of a function's
   declaration as it writes them, typedef-names and a template's parameters
   kept, which the model does not keep */
struct WrittenSignature {
    /* its return type ("auto" of a lambda's), and the ptr-operators before
       its name; `denoted`: the return type is the one the model has (a
       conversion function's, a trailing one's) */
    DiagnosticText result;
    bool denoted = false;
    /* ... `result` spells the trailing one of a template */
    bool trailing_followed = false;
    /* the parameter types, with no parentheses */
    DiagnosticText parameters;
};
/* false: a declaration whose spelling is not followed.  `of`: `function`'s
   declaration; `injected`: the class template specialization around it,
   whose injected-class-name clang prints with the template's parameters */
bool written_signature(Context &context, Function function,
                       Optional<Class> injected, WrittenSignature &out);
/* ... the parameter types of a function something is declared in: of a
   template's specialization those that depend on its parameters are the ones
   they denote ("f(int, ns::I)" of f(T, ns::I)) */
bool written_parameters_around(Context &context, Function function,
                               Optional<Class> injected, DiagnosticText &out);
/* `function`, a template's, is declared by syntax that written_signature
   reads again for each specialization: it stays (Context::keeps_syntax) */
void keep_written_signature(Context &context, Function function);
/* ... `declaration`, the function-definition, declaration or
   lambda-expression that declares what is declared at `where` */
void keep_declared_syntax(Context &context, Location where,
                          SyntaxElement declaration);
/* the name clang prints for the `place`th invented template parameter of
   `function`'s declaration ([dcl.fct]/19): "x:auto" for the parameter x;
   false: an unnamed one */
bool invented_parameter_name(Context &context, DiagnosticText &out,
                             Function function, uint32_t place);

} // namespace cplusplus::sema2
