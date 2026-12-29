/*
 * namespace-definition.cpp: [namespace.def] Namespace definition.
 *
 *     namespace-definition:
 *         named-namespace-definition
 *         unnamed-namespace-definition
 *         nested-namespace-definition
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_declaration;

extern "C++" {

namespace cplusplus::sema2
{

/* [namespace.def]/2, /5: the namespace a definition of this name
   extends, or a new one */
static Analysed<Namespace>
namespace_named(Context &context, SyntaxElement identifier, bool inline_);
/* [namespace.def]/2: a namespace of this name introduced in the
   current namespace or in a member of its inline namespace set */
static Optional<Namespace> previous_namespace(Scope region, Name name);

/*
 * [namespace.def]/1:
 *
 *     named-namespace-definition:
 *         'inline'_opt 'namespace' attribute-specifier-seq_opt identifier '{' namespace-body '}'
 */
void DeclarationRules::named_namespace_definition(
    syntax::NamedNamespaceDefinition written)
{
    /* [namespace.def]/6: the attributes appertain to the namespace */
    AttributeEffects effects;
    if (!attributes(context, written.attribute_specifier_seq(),
                    AttributeSubject::Namespace, effects))
        return;
    /* [ext:gnu_attributes]: GNU's follow the name */
    ScratchFrame<SyntaxElement> specifiers(context.scratch);
    syntax::gnu_attribute_specifiers(written, &specifiers);
    for (SyntaxElement e : specifiers)
        if (!attributes(context, e, AttributeSubject::Namespace, effects))
            return;
    SymbolAttributes rest = effects.symbol.without_visibility();
    rest.abi_tag = none_value;
    if (!(rest == SymbolAttributes()) && !no_effects(context, effects))
        return;
    auto defined = namespace_named(context, written.identifier(),
                                   syntax::namespace_is_inline(written));
    if (!defined)
        return;
    /* [impl.clang]: abi_tag is ignored on a namespace that is not inline */
    if (!defined->is_inline())
        effects.symbol.abi_tag = none_value;
    /* ([impl.clang]: of the namespace, whichever definition says it) */
    if (!(effects.symbol == SymbolAttributes()) || effects.symbol.advice.any())
        defined->add_symbol_attributes(context, effects.symbol);
    if (effects.symbol.visibility != SymbolVisibility::Unsaid)
        context.attributed_namespace(written);
    namespace_body(*defined, syntax::namespace_declarations(written));
}

/*
 * [namespace.def]/9: "A nested-namespace-definition with an
 * enclosing-namespace-specifier E, identifier I and namespace-body B is
 * equivalent to
 *
 *     namespace E { inline_opt namespace I { B } }
 *
 * where the optional inline is present if and only if the identifier I is
 * preceded by inline."
 */
void DeclarationRules::nested_namespace_definition(
    syntax::NestedNamespaceDefinition written)
{
    ScratchFrame<syntax::NestedNamespace> path(context.scratch);
    syntax::nested_namespaces(written, &path);
    nested_namespace(path, 0, syntax::namespace_declarations(written));
}

/* the namespace path[i] defined, the rest of the path in it, the body in
   the last */
void DeclarationRules::nested_namespace(
    const ScratchFrame<syntax::NestedNamespace> &path, uint32_t i,
    Optional<syntax::DeclarationSeq> body)
{
    auto defined =
        namespace_named(context, path[i].identifier, path[i].inline_);
    if (!defined)
        return;
    if (i + 1 == path.size()) {
        namespace_body(*defined, body);
        return;
    }
    EnteredScope inside(context, defined->members());
    nested_namespace(path, i + 1, body);
}

static Analysed<Namespace>
namespace_named(Context &context, SyntaxElement identifier, bool inline_)
{
    Name name = context.name(identifier);
    Location at = context.location(identifier);
    /* ([basic.link]/8: another module unit's is the same namespace) */
    if (context.several_module_units())
        context.share_name(name);
    /* [namespace.def]/2: "If the identifier, when looked up, refers to a
       namespace-name (but not a namespace-alias) that was introduced in the
       namespace in which the named-namespace-definition appears or that
       was introduced in a member of the inline namespace set of that
       namespace, the namespace-definition extends the previously-declared
       namespace." */
    if (auto extended = previous_namespace(context.scope(), name)) {
        /* [namespace.def]/5: "The inline keyword may be used on a
           namespace-definition that extends a namespace only if it was
           previously used on the namespace-definition that initially
           declared the namespace-name for that namespace." */
        if (inline_ && !extended->is_inline())
            return context.ill_formed(at, "namespace.def",
                                      "a namespace that is not inline "
                                      "extended as inline");
        context.declared_again(*extended, at);
        return *extended;
    }
    /* "Otherwise, the identifier is introduced as a namespace-name into
       the declarative region in which the named-namespace-definition
       appears."  [basic.scope.declarative]/4: no other entity of that
       name may be declared there */
    if (context.scope().find(name) ||
        context.scope().class_or_enumeration(name))
        return context.ill_formed(at, "basic.scope.declarative",
                                  "redefinition as a different kind of "
                                  "entity");
    /* [namespace.def]/5: "If the optional initial inline keyword appears in
       a namespace-definition for a particular namespace, that namespace is
       declared to be an inline namespace." */
    return context.declare_namespace(at, name, inline_);
}

/* [namespace.def]/8: "The inline namespace set of N is the transitive
   closure of all inline namespaces in N." */
static Optional<Namespace> previous_namespace(Scope region, Name name)
{
    if (auto found = region.find(name))
        if (auto named = found->as_namespace();
            named && named->scope() == region)
            return named;
    for (auto inner = region.first_inline_namespace(); inner;
         inner = inner->next_inline())
        if (auto found = previous_namespace(inner->members(), name))
            return found;
    return none_value;
}

/* [namespace.def]/3: "a namespace-definition contains declarations in its
   namespace-body", declared in the namespace's region */
void DeclarationRules::namespace_body(
    Namespace entered, Optional<syntax::DeclarationSeq> declarations)
{
    if (!declarations)
        return;
    EnteredScope body(context, entered.members());
    for (syntax::Declaration d : declarations->declarations()) {
        context.begins(context.location(d));
        declaration(d);
    }
}

} // namespace cplusplus::sema2

} // extern "C++"
