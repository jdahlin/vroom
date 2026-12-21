/*
 * sema2: [temp.expl.spec] explicit specializations of class and function
 * templates.
 */
#include "../basic/name-lookup.h"
#include "../declaration/declarations.h"
#include "templates.h"
#include "../../context/specializations.h"

namespace cplusplus::sema2
{

/*
 * [temp.expl.spec]/1:
 *
 *     explicit-specialization:
 *         'template' '<' '>' declaration
 */
Checked
DeclarationRules::explicit_specialization(ExplicitSpecialization written)
{
    Checked result = done;
    written.declaration().visit(Overloaded{
        [&](syntax::Declaration other) {
            result = context.not_yet(other, "temp.expl.spec",
                                     "this explicit-specialization");
        },
        [&](SimpleDeclaration d) {
            SyntaxElement only =
                syntax::only_decl_specifier(d.decl_specifier_seq());
            Optional<SimpleTemplateId> id;
            Optional<syntax::ClassSpecifier> specifier;
            if (only && !only.is_token() && !syntax::init_declarator_list(d) &&
                !d.attribute_specifier_seq())
                DeclSpecifier(only).visit(Overloaded{
                    [&](DeclSpecifier) {},
                    [&](syntax::ClassSpecifier s) {
                        s.class_head().class_head_name().visit(Overloaded{
                            [&](ClassHeadName) {},
                            [&](SimpleTemplateId t) {
                                id = t;
                                specifier = s;
                            },
                        });
                    },
                });
            if (!id) {
                result = context.not_yet(d, "temp.expl.spec",
                                         "this explicit-specialization");
                return;
            }
            result = explicit_class_specialization(*specifier, *id);
        },
        [&](FunctionDefinition d) {
            result = explicit_function_specialization(d);
        },
    });
    return result;
}

/* [temp.expl.spec]/7: "If a template, a member template or a member of a
   class template is explicitly specialized then that specialization shall
   be declared before the first use of that specialization that would
   cause an implicit instantiation to take place"; the class the
   specialization is, defined by the class-specifier */
Checked
DeclarationRules::explicit_class_specialization(syntax::ClassSpecifier written,
                                                SimpleTemplateId id)
{
    SyntaxElement name_written = id.template_id().name();
    Name name = context.name(name_written);
    auto found = NameLookup(context).unqualified(name, name_written);
    if (!found)
        return found.failure();
    Optional<Template> of;
    for (Declaration d : *found)
        if (!of)
            of = d.as_template();
    if (!of || of->templated() != DeclarationKind::Class)
        return context.ill_formed(name_written, "temp.names",
                                  "'{}' is not a class template", name);
    auto key = class_key(syntax::class_key(written.class_head()));
    if (!key)
        return context.not_yet(written, "class.pre", "this class-head");
    ScratchFrame<SyntaxElement> items(context.scratch);
    template_argument_items(id.template_id().arguments(), &items);
    ScratchFrame<TemplateArgument> arguments(context.scratch);
    if (Checked checked = template_arguments(*of, items, id, &arguments);
        !checked)
        return checked.failure();
    for (TemplateArgument argument : arguments)
        if (context.is_dependent(argument))
            return context.not_yet(id, "temp.spec.partial",
                                   "a partial specialization");
    Specializations published(context);
    if (auto earlier = published.find(*of, arguments.span())) {
        Class made = *earlier->declaration().as_class();
        /* [basic.def.odr]/1 (clang: "redefinition of 'B<int>'") */
        if (made.explicitly() == Explicitly::Specialized && made.is_defined())
            return context.ill_formed(
                id, "basic.def.odr", "redefinition of '{}'", Declaration(made));
        /* /7 (clang: "explicit specialization of 'B<int>' after
           instantiation") */
        if (made.is_defined())
            return context.ill_formed(id, "temp.expl.spec",
                                      "explicit specialization of '{}' "
                                      "after instantiation",
                                      Declaration(made));
        return context.not_yet(id, "temp.expl.spec",
                               "an explicit specialization declared before");
    }
    Class made = context.declare_hidden_class(of->scope(), context.location(id),
                                              name, *key);
    published.add(*of, arguments.span(), made);
    published.explicitly(made, Explicitly::Specialized);
    auto defined = class_body(written, made);
    if (!defined)
        return defined.failure();
    return done;
}

/* [temp.expl.spec]/1: an explicit specialization of a function template,
   the specialization deduced from its declaration's type
   ([temp.deduct.decl]) or named by a template-id; /14: "Whether an
   explicit specialization of a function or variable template is inline,
   constexpr, or an immediate function is determined by the explicit
   specialization and is independent of those properties of the template"
   (inline is not analysed yet: not inline) */
Checked
DeclarationRules::explicit_function_specialization(FunctionDefinition written)
{
    if (written.attribute_specifier_seq() || written.virt_specifier_seq() ||
        written.requires_clause() || !written.decl_specifier_seq())
        return context.not_yet(written, "temp.expl.spec",
                               "this explicit specialization");
    Restore<bool> template_ids(instantiating, true);
    DeclSpecifiers specifiers;
    auto returns =
        decl_specifier_seq(written.decl_specifier_seq(), true, specifiers);
    if (!returns)
        return returns.failure();
    if (specifiers.storage.kind != StorageClass::None || specifiers.typedef_ ||
        specifiers.friend_ || specifiers.virtual_ ||
        specifiers.constexpr_.kind != ConstexprKind::None)
        return context.not_yet(written.decl_specifier_seq(), "temp.expl.spec",
                               "an explicit specialization with these "
                               "specifiers");
    auto meaning = declarator(written.declarator(), *returns);
    if (!meaning)
        return meaning.failure();
    if (!meaning->function)
        return context.not_yet(meaning->id, "temp.expl.spec",
                               "an explicit specialization of a variable "
                               "template");
    Optional<SyntaxElement> specified;
    SyntaxElement id = meaning->id;
    if (!id.is_token() && id.kind() == SyntaxKind::SimpleTemplateId) {
        specified = id;
        id = SimpleTemplateId(id).template_id().name();
    }
    ParameterList declared = context.parameter_list(meaning->parameters);
    Name name = context.name(id);
    auto found = NameLookup(context).unqualified(name, id);
    if (!found)
        return found.failure();
    ScratchFrame<SyntaxElement> items(context.scratch);
    if (specified)
        if (SyntaxElement list =
                SimpleTemplateId(*specified).template_id().arguments())
            template_argument_items(list, &items);
    TemplateRules templates(context);
    Optional<Function> chosen;
    uint32_t matches = 0;
    for (Declaration d : *found) {
        auto t = d.as_template();
        if (!t)
            continue;
        ScratchFrame<TemplateArgument> given(context.scratch);
        if (specified)
            if (Checked checked =
                    template_arguments(*t, items, *specified, &given, true);
                !checked)
                return checked.failure();
        auto made = templates.declared_specialization(*t, meaning->type,
                                                      declared, given.span());
        if (!made)
            return made.failure();
        if (*made) {
            chosen = *made;
            matches++;
        }
    }
    /* (clang: "no function template matches function template
       specialization 'f'") */
    if (matches != 1)
        return context.ill_formed(id, "temp.expl.spec",
                                  "no function template matches function "
                                  "template specialization '{}'",
                                  name);
    /* [basic.def.odr]/1: two explicit specializations defined (clang:
       "redefinition of 'f<int>'") */
    if (chosen->explicitly() == Explicitly::Specialized)
        return context.ill_formed(id, "basic.def.odr", "redefinition of '{}'",
                                  Declaration(*chosen));
    /* /7: declared before its first use that would instantiate it, and
       before an explicit instantiation of it (clang: "explicit
       specialization of 'f<int>' after instantiation") */
    if (chosen->body() || chosen->instantiation() != Instantiation::NotBegun ||
        chosen->explicitly() != Explicitly::No)
        return context.ill_formed(id, "temp.expl.spec",
                                  "explicit specialization of '{}' after "
                                  "instantiation",
                                  Declaration(*chosen));
    /* /14: inline and constexpr as declared (neither is accepted above),
       not as the template; recorded before the body, where a recursive
       use names this specialization and instantiates nothing */
    context.make_not_inline(*chosen);
    context.make_constexpr(*chosen, ConstexprKind::None);
    Specializations(context).explicitly(*chosen, Explicitly::Specialized);
    auto body = function_body(written.function_body(), meaning->type,
                              meaning->parameters, *chosen);
    if (!body)
        return body.failure();
    return done;
}

} // namespace cplusplus::sema2
