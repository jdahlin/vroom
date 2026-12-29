/*
 * function-name.h: [ext:clang_predefined_names] the name of a function as
 * __func__ and __builtin_FUNCTION() give it, and as __PRETTY_FUNCTION__ and
 * std::source_location::function_name() do.
 */
#pragma once

#include "../../context/written-signature.h"

namespace cplusplus::sema2
{

/* `in`, a template's function or what is declared in one: each of its
   specializations spells its name from the syntax of `in` and of what it
   is declared in, which stays for them (Context::keeps_syntax) */
void keep_pretty_function_name(Context &context, Declaration in);
/* ... a class or closure: where a template copies one later, a source
   location of its implicit constructor names the functions it is in
   ([ext:clang_source_location]) */
void keep_names_around(Context &context, Class local);
/* [temp.inst], [dcl.fct.def.default]: `function`, which `definition`
   defines, is a template's, or `defaulted`: a specialization, or the
   definition made where the function is first needed, spells its name from
   this declarator, later */
void keep_function_declarator(Context &context, Function function,
                              SyntaxElement definition);
/* ... `member`, which the class being analysed declares: a class template's
   member's name is spelled from that declaration ([impl.clang]) */
void keep_member_declarator(Context &context, Function member);
/* ... a function template's declaration that is no definition, `pattern`
   its pattern */
void keep_template_declarator(Context &context, Function pattern,
                              SyntaxElement declaration);
/* (of an implicit constructor: `in` is its class) */
void append_function_name(Context &context, DiagnosticText &out,
                          Declaration in);
/* the names diagnostics print, "vector<int>": clang's */
class DefaultsLeftOut final : public ShownArguments
{
  public:
    explicit DefaultsLeftOut(Context &context) : context(context)
    {
    }
    uint32_t count(Specialization s) const override;

  private:
    Context &context;
};
/* which spelling of a function's name: clang's __PRETTY_FUNCTION__, or
   Microsoft's __FUNCSIG__ (the calling convention, "(void)") and __FUNCTION__
   (the qualified name, a template argument's class or enumeration with its
   key) */
enum class FunctionSpelling : uint8_t {
    Pretty,
    MicrosoftSignature,
    MicrosoftQualified,
};
/* false: a spelling which is not analysed yet, or one too long to keep */
bool append_pretty_function_name(
    Context &context, DiagnosticText &out, Declaration in,
    FunctionSpelling spelling = FunctionSpelling::Pretty);

} // namespace cplusplus::sema2
