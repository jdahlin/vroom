/*
 * attributes.h: [dcl.attr] what an attribute-token means, shared by the
 * rules of declarations and of statements.
 */
#ifndef VCC_CPLUSPLUS_SEMA2_RULES_ATTRIBUTES_H
#define VCC_CPLUSPLUS_SEMA2_RULES_ATTRIBUTES_H

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

/* [dcl.attr.grammar]/5: what an attribute-specifier-seq appertains to,
   by where it is written; Declared: the entities a declaration declares,
   of kinds its declarators decide */
enum class AttributeSubject : uint8_t {
    Declared,
    Function,
    Variable,
    DataMember,
    Parameter,
    Class,
    Enumeration,
    Enumerator,
    Namespace,
    Type,
    Statement,
    /* [dcl.pre]/3: an attribute-declaration's */
    Nothing,
};

/* what an attribute-token asks of sema2 */
enum class AttributeMeaning : uint8_t {
    /* [dcl.attr.fallthrough] */
    Fallthrough,
    /* C++23's assume ([ext:clang_later_edition_features]) */
    Assume,
    /* it changes nothing generated or laid out: a diagnostic, a hint to
       an optimizer or a tool ([dcl.attr.grammar]/6 for an
       implementation's) */
    Hint,
    NamesLock,
    /* GNU's visibility: of the default visibility, a hint */
    Visibility,
    /* GNU's abi_tag: on a namespace, nothing (its members' names carry
       the namespace already) */
    AbiTag,
    /* what it changes sema2 does not do yet */
    NotAnalysed,
};

struct AttributeRule {
    const char *identifier;
    AttributeMeaning meaning;
    /* the namespaces it is in: bits of SourceReader::AttributeNamespace */
    uint8_t scopes;
    /* what it may appertain to: bits of AttributeSubject (all: no rule) */
    uint16_t subjects;
    /* clang's words for those, in "only applies to ..." */
    const char *applies_to;
    /* [impl.clang] on another entity: ignored with a warning
       (-Wignored-attributes), not an error */
    bool elsewhere_ignored;
    const char *subclause;
};

/* the rule of an attribute ({}: one sema2 has no row for) */
Optional<const AttributeRule &>
attribute_rule(Context &context, const syntax::SyntaxAttribute &a);

/* an attribute after a parameter's declarator that the parser left out of
   the tree */
Checked dropped_attribute(Context &context, SyntaxElement declarator);

/* [dcl.attr.grammar]/5: each attribute of `seq` appertains to `subject`:
   what it may appertain to checked (its arguments the parser's), one
   sema2 cannot
   honour refused */
[[nodiscard]] Checked attributes(Context &context, SyntaxElement seq,
                                 AttributeSubject subject);

/* [dcl.attr.noreturn]: `seq` has the standard noreturn attribute */
bool has_noreturn(Context &context, SyntaxElement seq);
/* [ext:gnu_attributes]: `seq` has __attribute__((nonnull)) */
bool has_nonnull(Context &context, SyntaxElement seq);

} // namespace cplusplus::sema2

#endif
