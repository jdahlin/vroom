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
            Optional<SyntaxElement> class_keyword;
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
                                class_keyword =
                                    syntax::class_key(s.class_head());
                            },
                        });
                    },
                    /* (declared, not defined) */
                    [&](syntax::ElaboratedClassSpecifier s) {
                        if (s.nested_name_specifier() ||
                            s.attribute_specifier_seq())
                            return;
                        if (SimpleTemplateId named = s.simple_template_id()) {
                            id = named;
                            class_keyword = syntax::class_key(s);
                        }
                    },
                });
            if (!id && syntax::init_declarator_list(d)) {
                result = explicit_variable_specialization(d);
                return;
            }
            if (!id) {
                result = context.not_yet(d, "temp.expl.spec",
                                         "this explicit-specialization");
                return;
            }
            result =
                explicit_class_specialization(*class_keyword, specifier, *id);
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
   specialization is, defined by the class-specifier (none: declared) */
Checked DeclarationRules::explicit_class_specialization(
    SyntaxElement class_keyword, Optional<syntax::ClassSpecifier> written,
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
    /* /3: "in any scope in which the corresponding primary template may
       be defined": a namespace enclosing its template's ([namespace.memdef]
       /2), checked before anything is published */
    if (Checked checked = specialized_in_scope(*of, name_written); !checked)
        return checked;
    auto key = class_key(class_keyword);
    if (!key)
        return context.not_yet(id, "class.pre", "this class-head");
    ScratchFrame<SyntaxElement> items(context.scratch);
    template_argument_items(id.template_id().arguments(), &items);
    ScratchFrame<TemplateArgument> arguments(context.scratch);
    {
        Restore<bool> exempt(context.access_exempt, true);
        if (Checked checked = template_arguments(*of, items, id, &arguments);
            !checked)
            return checked.failure();
    }
    for (TemplateArgument argument : arguments)
        if (context.is_dependent(argument))
            return context.not_yet(id, "temp.spec.partial",
                                   "a partial specialization");
    Specializations published(context);
    if (auto earlier = published.find(*of, arguments.span())) {
        Class made = *earlier->declaration().as_class();
        /* (declared again, or first declared after its definition) */
        if (!written && made.explicitly() == Explicitly::Specialized)
            return done;
        /* [basic.def.odr]/1 (clang: "redefinition of 'B<int>'") */
        if (made.explicitly() == Explicitly::Specialized && made.is_defined())
            return context.ill_formed(
                id, "basic.def.odr", "redefinition of '{}'", Declaration(made));
        /* /7 (clang: "explicit specialization of 'B<int>' after
           instantiation") */
        if (made.is_defined() ||
            made.instantiation() != Instantiation::NotBegun)
            return context.ill_formed(id, "temp.expl.spec",
                                      "explicit specialization of '{}' "
                                      "after instantiation",
                                      Declaration(made));
        /* [temp.inst]/2: only declared (named where a complete type was
           not needed): this definition is its */
        published.explicitly(made, Explicitly::Specialized);
        if (!written)
            return done;
        auto defined = class_body(*written, made);
        if (!defined)
            return defined.failure();
        return done;
    }
    Class made = context.declare_hidden_class(of->scope(), context.location(id),
                                              name, *key);
    published.add(*of, arguments.span(), made);
    published.explicitly(made, Explicitly::Specialized);
    if (!written)
        return done;
    auto defined = class_body(*written, made);
    if (!defined)
        return defined.failure();
    return done;
}

/* [temp.expl.spec]/1: a variable template's */
Checked
DeclarationRules::explicit_variable_specialization(SimpleDeclaration written)
{
    ScratchFrame<SyntaxElement> declarators(context.scratch);
    syntax::init_declarators(syntax::init_declarator_list(written),
                             &declarators);
    syntax::InitDeclaratorParts parts =
        syntax::init_declarator_parts(declarators[0]);
    if (declarators.size() != 1 || parts.requires_clause ||
        written.attribute_specifier_seq() ||
        syntax::qualified_declarator_id(parts.declarator))
        return context.not_yet(written, "temp.expl.spec",
                               "this explicit-specialization");
    Restore<bool> template_ids(instantiating, true);
    Restore<bool> exempt(context.access_exempt, true);
    DeclSpecifiers specifiers{.placeholder_allowed = true};
    auto type =
        decl_specifier_seq(written.decl_specifier_seq(), true, specifiers);
    if (!type)
        return type.failure();
    auto meaning = declarator(parts.declarator, *type);
    if (!meaning)
        return meaning.failure();
    if (Checked checked = return_placeholder(specifiers, *meaning); !checked)
        return checked;
    if (meaning->function || specifiers.typedef_ || specifiers.friend_ ||
        specifiers.typeless)
        return context.not_yet(written, "temp.expl.spec",
                               "this explicit-specialization");
    context.access_exempt = false;
    return explicit_variable_specialization(*meaning, specifiers,
                                            parts.initializer);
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
    Restore<bool> exempt(context.access_exempt, true);
    DeclSpecifiers specifiers{.placeholder_allowed = true};
    auto returns =
        decl_specifier_seq(written.decl_specifier_seq(), true, specifiers);
    if (!returns)
        return returns.failure();
    if (specifiers.storage.kind != StorageClass::None || specifiers.typedef_ ||
        specifiers.friend_ || specifiers.virtual_ || specifiers.typeless ||
        specifiers.constexpr_.kind != ConstexprKind::None)
        return context.not_yet(written.decl_specifier_seq(), "temp.expl.spec",
                               "an explicit specialization with these "
                               "specifiers");
    auto meaning = declarator(written.declarator(), *returns);
    if (!meaning)
        return meaning.failure();
    if (Checked checked = return_placeholder(specifiers, *meaning); !checked)
        return checked.failure();
    if (!meaning->function)
        return context.not_yet(meaning->id, "temp.expl.spec",
                               "an explicit specialization of a variable "
                               "template");
    /* /3, [namespace.memdef]/2: declared by an unqualified name, of a
       template of the namespace it is declared in or of one of its inline
       namespace set (clang matches no other) */
    auto named = named_specialization(*meaning, SpecializationDeclared{},
                                      context.scope());
    if (!named)
        return named.failure();
    SyntaxElement id = named->id;
    Optional<Function> chosen = named->chosen;
    uint32_t matches = named->matches;
    Name name = named->name;
    /* (clang: "no function template matches function template
       specialization 'f'") */
    if (matches != 1)
        return context.ill_formed(id, "temp.expl.spec",
                                  "no function template matches function "
                                  "template specialization '{}'",
                                  name);
    /* [basic.def.odr]/1: two explicit specializations defined (clang:
       "redefinition of 'f<int>'") */
    if (chosen->explicitly() == Explicitly::Specialized && chosen->body())
        return context.ill_formed(id, "basic.def.odr", "redefinition of '{}'",
                                  Declaration(*chosen));
    /* /7: declared before its first use that would instantiate it, and
       before an explicit instantiation of it (clang: "explicit
       specialization of 'f<int>' after instantiation") */
    if (chosen->explicitly() != Explicitly::Specialized &&
        (chosen->body() || chosen->instantiation() != Instantiation::NotBegun ||
         chosen->explicitly() != Explicitly::No))
        return context.ill_formed(id, "temp.expl.spec",
                                  "explicit specialization of '{}' after "
                                  "instantiation",
                                  Declaration(*chosen));
    /* one declared before (by a call's overload resolution) has its
       template's properties, made before this declaration's (/14) */
    if (chosen->explicitly() != Explicitly::Specialized)
        return context.not_yet(id, "temp.expl.spec",
                               "an explicit specialization of a "
                               "specialization declared before");
    context.access_exempt = false;
    auto body = function_body(written.function_body(), meaning->type,
                              meaning->parameters, *chosen);
    if (!body)
        return body.failure();
    return done;
}

/* whether `f`, declared by an unqualified name in `here`, is a member of
   `here`: of its namespace or of an inline namespace of it
   ([namespace.def]/7) */
bool DeclarationRules::in_namespace_of(Scope here, Declaration d)
{
    for (Optional<Scope> region = d.scope(); region;
         region = region->enclosing()) {
        if (*region == here)
            return true;
        Optional<Declaration> owner = region->owner();
        if (!owner || !owner->as_namespace() ||
            !owner->as_namespace()->is_inline())
            return false;
    }
    return false;
}

Analysed<DeclarationRules::NamedSpecialization>
DeclarationRules::named_specialization(const DeclaratorMeaning &meaning,
                                       Optional<SpecializationDeclared> own,
                                       Optional<Scope> here)
{
    Optional<SyntaxElement> specified;
    SyntaxElement id = meaning.id;
    if (!id.is_token() && id.kind() == SyntaxKind::SimpleTemplateId) {
        specified = id;
        id = SimpleTemplateId(id).template_id().name();
    }
    NamedSpecialization named{.id = id, .name = context.name(id)};
    ParameterList declared = context.parameter_list(meaning.parameters);
    auto found = NameLookup(context).unqualified(named.name, named.id);
    if (!found)
        return found.failure();
    ScratchFrame<SyntaxElement> items(context.scratch);
    if (specified)
        if (SyntaxElement list =
                SimpleTemplateId(*specified).template_id().arguments())
            template_argument_items(list, &items);
    TemplateRules templates(context);
    OwnedArray<Template> left;
    for (Declaration d : *found) {
        auto t = d.as_template();
        if (t && t->templated() == DeclarationKind::Function &&
            (!here || in_namespace_of(*here, *t)))
            left.append(*t);
    }
    /* [temp.deduct.decl]/2: of several that match, the one partial ordering
       selects: the most specialized are tried first, and after a match only
       those it is not more specialized than (a specialization is made with
       `own` of the one chosen alone) */
    constexpr uint32_t whole = TemplateRules::whole_type;
    Optional<Template> best;
    while (!left.empty()) {
        uint32_t next = 0;
        for (uint32_t i = 1; i < left.size(); i++)
            if (templates.more_specialized(left[i], left[next], whole))
                next = i;
        Template t = left[next];
        left[next] = left[left.size() - 1];
        left.resize(left.size() - 1);
        if (best && templates.more_specialized(*best, t, whole))
            continue;
        ScratchFrame<TemplateArgument> given(context.scratch);
        if (specified)
            if (Checked checked =
                    template_arguments(t, items, *specified, &given, true);
                !checked)
                return checked.failure();
        Optional<SpecializationDeclared> with;
        if (!best)
            with = own;
        auto made = templates.declared_specialization(t, meaning.type, declared,
                                                      given.span(), with);
        if (!made)
            return made.failure();
        if (!*made)
            continue;
        if (!best) {
            named.chosen = *made;
            best = t;
        }
        named.matches++;
    }
    /* [temp.explicit]/4: or a member function of a class template
       specialization, of the declared parameter types */
    if (named.matches || specified || !instantiating)
        return named;
    for (Declaration d : *found) {
        auto f = d.as_function();
        if (!f || !d.instantiated_from() ||
            !(f->declared_return_type() == meaning.type))
            continue;
        ParameterList of = f->parameters();
        auto theirs = of.begin();
        auto mine = declared.begin();
        while (theirs != of.end() && mine != declared.end() &&
               (*theirs).type == (*mine).type) {
            ++theirs;
            ++mine;
        }
        if (theirs == of.end() && mine == declared.end()) {
            named.chosen = *f;
            named.matches++;
        }
    }
    return named;
}

} // namespace cplusplus::sema2
