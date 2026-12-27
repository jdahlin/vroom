/*
 * dump-struct.h: [ext:clang_builtin_functions] __builtin_dump_struct
 * (pointer, print, arguments...): "takes a pointer to a structure and a
 * printing function": the calls of the function that print the object.
 */
#ifndef VROOM_FRONTEND_CPLUSPLUS_SEMA2_RULES_EXPRESSION_DUMP_STRUCT_H
#define VROOM_FRONTEND_CPLUSPLUS_SEMA2_RULES_EXPRESSION_DUMP_STRUCT_H

#include "expressions.h"

namespace cplusplus::sema2
{

class StructDump
{
  public:
    /* `arguments`: the builtin's own */
    StructDump(Context &context, Location at,
               const ScratchFrame<Expression> &arguments)
        : context(context), at(at), given(arguments)
    {
    }
    /* the calls, an expression of type void */
    Analysed<Expression> made();

  private:
    /* print(arguments..., format, values...) */
    Checked print(const char *format, const ScratchFrame<Expression> &values);
    Checked print(const char *format);
    Analysed<Expression> called(const ScratchFrame<Expression> &arguments);
    Expression text(const char *characters) const;
    Expression text(const DiagnosticText &characters) const;
    Expression type_name(Type type) const;
    Expression indentation(uint32_t depth) const;
    /* the class's name (after `depth` levels of indentation), its bases and
       members in braces; `object` an lvalue of it */
    Checked record(Class c, Expression object, uint32_t depth);
    Checked members(Class c, Expression object, uint32_t depth);
    Checked member(DataMember member, Expression object, uint32_t depth);
    /* what the printing function was given, of the call that failed */
    void append_argument(DiagnosticText &out, Expression argument) const;

    Context &context;
    Location at;
    const ScratchFrame<Expression> &given;
    OwnedArray<Statement> calls;
};

} // namespace cplusplus::sema2

#endif
