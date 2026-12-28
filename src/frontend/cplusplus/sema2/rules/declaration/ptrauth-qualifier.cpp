/*
 * ptrauth-qualifier.cpp: [ext:clang_ptrauth_qualifier] __ptrauth(key,
 * address discrimination, extra discriminator), how a pointer is signed in
 * memory.  vcc has no pointer authentication (clang's -fptrauth-intrinsics):
 * the qualifier is checked, then ill-formed as clang has it without the
 * option, and the type goes on without it.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_declaration;
import :rules_expression;
import :rules_initialization;

extern "C++" {

namespace cplusplus::sema2
{

namespace
{
static constexpr const char *rule = "ext:clang_ptrauth_qualifier";

/* clang's isSignableType: a pointer that points to an object or a function,
   or an integer of its size */
bool may_be_signed(const Context &context, Type type)
{
    if (type.is_dependent() || type.as_pointer())
        return true;
    if (!type.is_integral())
        return false;
    auto layout = context.layout(type);
    return layout && layout->size == context.pointer_layout().size;
}
} // namespace

/* the integral constant expression `written` ({}: none, which is
   reported) */
Analysed<Optional<common::Int128>>
DeclarationRules::ptrauth_argument(SyntaxElement written)
{
    auto made = ExpressionRules(context).expression(written);
    if (!made)
        return made.failure();
    Expression value = *made;
    Type read = value.type().loaded_type();
    if (!value.is_value_dependent() &&
        (read.is_integral() || read.is_unscoped_enumeration())) {
        auto constant = InitializationRules(context).promoted_value(value);
        if (!constant)
            return constant.failure();
        if (*constant)
            return Optional<common::Int128>(
                context.integer_of(**constant, value.type().representation()));
    }
    (void)context.ill_formed(written, rule,
                             "expression is not an integer constant "
                             "expression");
    return Optional<common::Int128>();
}

void DeclarationRules::ptrauth_qualifier(SyntaxElement written, Type type)
{
    ScratchFrame<SyntaxElement> arguments(context.scratch);
    syntax::ptrauth_arguments(ClangPtrauthQualifier(written), &arguments);
    if (arguments.size() > 3) {
        (void)context.ill_formed(written, rule,
                                 "'__ptrauth' qualifier must take between 1 "
                                 "and 3 arguments");
        return;
    }
    /* ([impl.clang]: without a key the others are not looked at) */
    bool valid = true;
    for (uint32_t i = 0; i < arguments.size(); i++) {
        auto read = ptrauth_argument(arguments[i]);
        if (!read)
            return;
        if (!*read) {
            if (i == 0)
                return;
            valid = false;
            continue;
        }
        common::Int128 value = **read;
        /* ([impl.clang]: AArch64's keys ia, ib, da and db; no other target
           has one) */
        if (i == 0 && (context.is_x86_64() || value < 0 || value > 3)) {
            (void)context.ill_formed(arguments[i], rule,
                                     "{} does not identify a valid pointer "
                                     "authentication key for the current "
                                     "target",
                                     value);
            return;
        }
        if (i == 1 && (value < 0 || value > 1)) {
            (void)context.ill_formed(arguments[i], rule,
                                     "invalid address discrimination flag "
                                     "'{}'; '__ptrauth' requires '0' or '1'",
                                     value);
            valid = false;
        }
        if (i == 2 && (value < 0 || value > 65535)) {
            (void)context.ill_formed(arguments[i], rule,
                                     "invalid extra discriminator flag '{}'; "
                                     "'__ptrauth' requires a value between "
                                     "'0' and '65535'",
                                     value);
            valid = false;
        }
    }
    if (!valid)
        return;
    if (!may_be_signed(context, type)) {
        (void)context.ill_formed(written, rule,
                                 "'__ptrauth' qualifier only applies to "
                                 "pointer or pointer sized integer types; "
                                 "'{}' is invalid",
                                 type);
        return;
    }
    (void)context.ill_formed(written, rule,
                             "this target does not support pointer "
                             "authentication");
}

} // namespace cplusplus::sema2

} // extern "C++"
