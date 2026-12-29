/*
 * vtable-signing.cpp: [ext:clang_ptrauth_vtable_pointer]
 * [[clang::ptrauth_vtable_pointer(key, address discrimination, extra
 * discrimination, discriminator)]], how a polymorphic class's vtable pointers
 * are signed.  vcc has no pointer authentication (-fptrauth-calls): the
 * policy is checked, and changes nothing.
 */
module;

#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_declaration;
import :model;

extern "C++" {

namespace cplusplus::sema2
{

namespace
{

/* what one of the first three arguments may name; a default (the first
   name) has nothing to name without -fptrauth-calls */
struct Policy {
    std::array<const char *, 4> names;
    const char *unknown;
    const char *undefaulted;
};
static constexpr std::array policies = {
    Policy{.names = {"default_key", "no_authentication", "process_dependent",
                     "process_independent"},
           .unknown = "invalid authentication key '{}'",
           .undefaulted = "cannot specify a default vtable pointer "
                          "authentication key with no default set"},
    Policy{.names = {"default_address_discrimination",
                     "no_address_discrimination", "address_discrimination", ""},
           .unknown = "invalid address discrimination mode '{}'",
           .undefaulted = "cannot specify a default vtable pointer "
                          "authentication address discrimination mode with no "
                          "default set"},
    Policy{.names = {"default_extra_discrimination", "no_extra_discrimination",
                     "type_discrimination", "custom_discrimination"},
           .unknown = "invalid extra discrimination selection '{}'",
           .undefaulted = "cannot specify a default vtable pointer "
                          "authentication discriminator with no default set"},
};
static constexpr const char *rule = "ext:clang_ptrauth_vtable_pointer";

} // namespace

Checked vtable_signing(Context &context, const syntax::SyntaxAttribute &a)
{
    ScratchFrame<SyntaxElement> tokens(context.scratch);
    syntax::attribute_argument_tokens(a.arguments, &tokens);
    ScratchFrame<SyntaxElement> arguments(context.scratch);
    /* (none of the names is followed by another token) */
    bool single = true;
    bool wanted = true;
    SyntaxElement comma;
    for (SyntaxElement e : tokens) {
        if (e.is(PreprocessingOpOrPunc::Comma)) {
            comma = e;
            wanted = true;
        } else if (wanted) {
            arguments.append(e);
            wanted = false;
        } else if (arguments.size() <= policies.size()) {
            single = false;
        }
    }
    if (comma && wanted)
        return context.ill_formed(comma, rule, "expected expression");
    if (arguments.size() < policies.size())
        return context.ill_formed(a.name, rule,
                                  "'clang::ptrauth_vtable_pointer' attribute "
                                  "takes at least 3 arguments");
    for (uint32_t i = 0; i < policies.size(); i++) {
        if (!single || !arguments[i].is_identifier())
            return context.ill_formed(arguments[i], rule,
                                      "'clang::ptrauth_vtable_pointer' "
                                      "attribute requires an identifier");
        const Policy &policy = policies[i];
        if (context.spells(arguments[i], policy.names[0]))
            return context.ill_formed(arguments[i], rule, policy.undefaulted);
        bool known = false;
        for (const char *name : policy.names)
            known = known || context.spells(arguments[i], name);
        if (!known)
            return context.ill_formed(arguments[i], rule, policy.unknown,
                                      context.name(arguments[i]));
    }
    bool custom = context.spells(arguments[2], "custom_discrimination");
    if (custom && arguments.size() == 3)
        return context.ill_formed(arguments[2], rule,
                                  "missing custom discrimination");
    uint32_t most = 3;
    if (custom)
        most = 4;
    if (arguments.size() > most)
        return context.ill_formed(a.name, rule,
                                  "'clang::ptrauth_vtable_pointer' attribute "
                                  "takes no more than {} arguments",
                                  most);
    /* ([impl.clang]: a 32-bit value) */
    if (custom && context.integer_literal_known(arguments[3]) &&
        context.integer_literal_value(arguments[3]) > UINT32_MAX)
        return context.ill_formed(arguments[3], rule,
                                  "invalid custom discrimination");
    return done;
}

Checked vtable_signed(Context &context, Location at, Class of)
{
    for (BaseClass base : of.bases())
        if (base.base.is_polymorphic())
            return context.ill_formed(at, rule,
                                      "cannot set vtable pointer "
                                      "authentication on '{}' which is a "
                                      "subclass of polymorphic type '{}'",
                                      Declaration(of), Declaration(base.base));
    if (!of.is_polymorphic() && !of.dependent_base_count())
        return context.ill_formed(at, rule,
                                  "cannot set vtable pointer authentication "
                                  "on monomorphic type '{}'",
                                  Declaration(of));
    return done;
}

} // namespace cplusplus::sema2

} // extern "C++"
