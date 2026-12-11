/*
 * attribute-names.h: the attribute names both the parser and the analysis
 * of [dcl.attr] read: the standard attributes' table, name comparisons and
 * the attributes the parser skips.  Internal linkage, as in the files that
 * include it.
 */
#ifndef VCC_CPLUSPLUS_ATTRIBUTE_NAMES_H
#define VCC_CPLUSPLUS_ATTRIBUTE_NAMES_H

#include "../../cplusplus-internal.h"

namespace cplusplus
{
namespace
{

/*
 * The standard attributes ([dcl.attr]) and what their attribute-token
 * allows of an attribute-argument-clause.
 */
enum class StandardArguments {
    /* not one of the standard's attribute-tokens */
    NotStandard,
    /* "no attribute-argument-clause shall be present" */
    None,
    /* "An attribute-argument-clause may be present and, if present, it
       shall have the form: ( string-literal )" */
    StringLiteral,
};

struct StandardAttribute {
    const char *token;
    StandardArguments arguments;
    const char *subclause;
    /* what its subclause says it may appertain to (other: a parameter,
       typedef-name, namespace, enumerator, label) */
    AttributeSubjects subjects;
};

/* [dcl.attr.deprecated]/2, [dcl.attr.unused]/2: "a class, a typedef-name,
   a variable, a non-static data member, a function, ..., an enumeration,
   an enumerator" */
constexpr AttributeSubjects declared_entities =
    AttributeSubject::Class | AttributeSubject::Variable |
    AttributeSubject::DataMember | AttributeSubject::Function |
    AttributeSubject::Enumeration | AttributeSubject::Other;

/*
 * "It shall appear at most once in each attribute-list", which each of
 * these subclauses says in n4861, is not checked: P2156R1 (C++23) removed
 * it, and implementations apply that to every edition.
 */
constexpr StandardAttribute standard_attributes[] = {
    {.token = "carries_dependency",
     .arguments = StandardArguments::None,
     .subclause = "dcl.attr.depend",
     .subjects = AttributeSubject::Function | AttributeSubject::Other},
    {.token = "deprecated",
     .arguments = StandardArguments::StringLiteral,
     .subclause = "dcl.attr.deprecated",
     .subjects = declared_entities},
    {.token = "fallthrough",
     .arguments = StandardArguments::None,
     .subclause = "dcl.attr.fallthrough",
     .subjects = AttributeSubject::Statement},
    {.token = "likely",
     .arguments = StandardArguments::None,
     .subclause = "dcl.attr.likelihood",
     .subjects = AttributeSubject::Statement | AttributeSubject::Other},
    {.token = "unlikely",
     .arguments = StandardArguments::None,
     .subclause = "dcl.attr.likelihood",
     .subjects = AttributeSubject::Statement | AttributeSubject::Other},
    {.token = "maybe_unused",
     .arguments = StandardArguments::None,
     .subclause = "dcl.attr.unused",
     .subjects = declared_entities},
    {.token = "nodiscard",
     .arguments = StandardArguments::StringLiteral,
     .subclause = "dcl.attr.nodiscard",
     .subjects = AttributeSubject::Function | AttributeSubject::Class |
                 AttributeSubject::Enumeration},
    {.token = "noreturn",
     .arguments = StandardArguments::None,
     .subclause = "dcl.attr.noreturn",
     .subjects = AttributeSubject::Function},
    {.token = "no_unique_address",
     .arguments = StandardArguments::None,
     .subclause = "dcl.attr.nouniqueaddr",
     .subjects = AttributeSubject::DataMember},
};

Optional<const StandardAttribute &> find_standard_attribute(const char *s,
                                                            size_t n)
{
    for (const StandardAttribute &a : standard_attributes)
        if (strlen(a.token) == n && !memcmp(a.token, s, n))
            return a;
    return none_value;
}

/* an attribute-token's identifier without the __ before and after that
   implementations allow ([dcl.attr.grammar]/5 reserves them) */
void attribute_name(const OwnedBuffer &spelling, const char **name,
                    size_t *length)
{
    *name = spelling.data();
    *length = spelling.size();
    if (*length > 4 && (*name)[0] == '_' && (*name)[1] == '_' &&
        (*name)[*length - 1] == '_' && (*name)[*length - 2] == '_') {
        *name += 2;
        *length -= 4;
    }
}

bool name_is(const char *name, size_t length, const char *s)
{
    return strlen(s) == length && !memcmp(name, s, length);
}

template <size_t N>
bool one_of(const char *name, size_t length, const char *const (&names)[N])
{
    /* (the first character before the length: most names differ there) */
    for (const char *s : names)
        if (length && s[0] == name[0] && name_is(name, length, s))
            return true;
    return false;
}

/* the thread-safety attributes (libc++'s _LIBCPP_CAPABILITY, ...):
   checked only under -Wthread-safety, which vcc does not do */
constexpr const char *thread_safety[] = {"capability",
                                         "lockable",
                                         "scoped_lockable",
                                         "acquire_capability",
                                         "acquire_shared_capability",
                                         "release_capability",
                                         "release_shared_capability",
                                         "release_generic_capability",
                                         "try_acquire_capability",
                                         "try_acquire_shared_capability",
                                         "requires_capability",
                                         "requires_shared_capability",
                                         "no_thread_safety_analysis",
                                         "guarded_by",
                                         "pt_guarded_by",
                                         "guarded_var",
                                         "pt_guarded_var",
                                         "acquired_before",
                                         "acquired_after",
                                         "locks_excluded",
                                         "assert_capability",
                                         "assert_shared_capability",
                                         "exclusive_lock_function",
                                         "shared_lock_function",
                                         "unlock_function",
                                         "exclusive_trylock_function",
                                         "shared_trylock_function",
                                         "exclusive_locks_required",
                                         "shared_locks_required",
                                         "lock_returned",
                                         "assert_exclusive_lock",
                                         "assert_shared_lock"};

} // namespace
} // namespace cplusplus

#endif
