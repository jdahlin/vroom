/*
 * class-specifier.cpp: [class.pre] class definitions, [class.mem] their
 * members, [dcl.type.elab] a class declared by an elaborated-type-specifier.
 *
 *     class-specifier:
 *         class-head '{' member-specification_opt '}'
 *     class-head:
 *         class-key attribute-specifier-seq_opt class-head-name class-virt-specifier_opt base-clause_opt
 *         class-key attribute-specifier-seq_opt base-clause_opt
 *
 * A class is no type of the model's yet: a declaration whose
 * decl-specifier-seq is a class-specifier or elaborated-type-specifier
 * alone, with no declarator, is analysed; a class named as the type of
 * something is refused.
 */
#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

bool DeclarationRules::class_declaration(syntax::DeclSpecifierSeq specifiers,
                                         SyntaxElement declarators)
{
    SyntaxElement only;
    uint32_t count = 0;
    for (SyntaxElement e : specifiers.elements()) {
        only = e;
        count++;
    }
    if (count != 1 || only.is_token())
        return false;
    using namespace syntax;
    bool is_class = DeclSpecifier(only).visit(Overloaded{
        [&](DeclSpecifier) { return false; },
        [&](ClassSpecifier) { return true; },
        [&](ElaboratedClassSpecifier) { return true; },
    });
    if (!is_class)
        return false;
    if (declarators) {
        context.not_yet(declarators, "class.pre",
                        "a declarator whose type is a class");
        return true;
    }
    DeclSpecifier(only).visit(Overloaded{
        [&](DeclSpecifier) {},
        [&](ClassSpecifier c) { class_specifier(c); },
        [&](ElaboratedClassSpecifier c) { elaborated_class(c); },
    });
    return true;
}

/* [class.pre]/1: class-key ::= class | struct | union */
static Optional<ClassKey> class_key(SyntaxElement keyword)
{
    switch (keyword.keyword()) {
    case StandardKeyword::Class:
        return ClassKey::Class;
    case StandardKeyword::Struct:
        return ClassKey::Struct;
    case StandardKeyword::Union:
        return ClassKey::Union;
    default:
        return none_value;
    }
}

void DeclarationRules::class_specifier(syntax::ClassSpecifier written)
{
    syntax::ClassHead head = written.class_head();
    if (head.attribute_specifier_seq()) {
        context.not_yet(head.attribute_specifier_seq(), "dcl.attr.grammar",
                        "an attribute");
        return;
    }
    if (head.base_clause()) {
        context.not_yet(head.base_clause(), "class.derived", "a base-clause");
        return;
    }
    if (!head.identifier()) {
        context.not_yet(head, "class.pre",
                        "an unnamed class or a class-head-name with a "
                        "nested-name-specifier");
        return;
    }
    auto key = class_key(head[0]);
    if (!key) {
        context.not_yet(head, "class.pre", "this class-head");
        return;
    }
    auto defined = class_named(head[0], head.identifier(), *key, true);
    if (!defined)
        return;
    {
        EnteredScope body(context, defined->members());
        if (written.member_specification())
            member_specification(SyntaxRef(written.member_specification()));
    }
    /* [class.mem]/7: "A class is considered a completely-defined object
       type (or complete type) at the closing } of the class-specifier." */
    context.define_class(*defined);
}

/*
 *     elaborated-type-specifier:
 *         class-key attribute-specifier-seq_opt nested-name-specifier_opt identifier
 *         ...
 *
 * [class.name]/2: "A class declaration introduces the class name into the
 * scope where it is declared"; the class-key alone and an identifier
 */
void DeclarationRules::elaborated_class(
    syntax::ElaboratedClassSpecifier written)
{
    auto key = class_key(written[0]);
    if (!key || written.attribute_specifier_seq() ||
        written.nested_name_specifier() || written.simple_template_id() ||
        !written.identifier()) {
        context.not_yet(written, "dcl.type.elab",
                        "this elaborated-type-specifier");
        return;
    }
    class_named(written[0], written.identifier(), *key, false);
}

Analysed<Class> DeclarationRules::class_named(SyntaxElement key_at,
                                              SyntaxElement id, ClassKey key,
                                              bool definition)
{
    Name name = context.name(id);
    auto previous = context.scope().find(name);
    if (!previous)
        return context.declare_class(context.location(id), name, key);
    auto earlier = previous->as_class();
    /* [class.name]/2: a class name may be hidden by a variable or function
       of its name in its scope */
    if (!earlier && (previous->as_function() || previous->as_variable()))
        return context.not_yet(id, "class.name",
                               "a class and a variable or function of one "
                               "name");
    if (!earlier)
        return context.ill_formed(id, "basic.scope.declarative",
                                  "redefinition as a different kind of "
                                  "entity");
    /* [dcl.type.elab]/3: "The class-key ... shall agree in kind with the
       declaration to which the name ... refers": union, or not */
    if ((key == ClassKey::Union) != (earlier->key() == ClassKey::Union))
        return context.ill_formed(key_at, "dcl.type.elab",
                                  "a class-key that does not agree with the "
                                  "class's declaration");
    /* [basic.def.odr]/1: "No translation unit shall contain more than one
       definition of any ... class type" */
    if (definition && earlier->is_defined())
        return context.ill_formed(id, "basic.def.odr",
                                  "redefinition of a class");
    return earlier;
}

/*
 * [class.mem]/1:
 *
 *     member-specification:
 *         member-declaration member-specification_opt
 *         access-specifier ':' member-specification_opt
 *
 * (the parse gives a member function's function-definition in place of
 * its member-declaration; access is not checked yet)
 */
void DeclarationRules::member_specification(SyntaxRef written)
{
    for (SyntaxElement e : written.elements()) {
        if (e.is_token())
            continue;
        /* (a nested member-specification: the grammar's recursion) */
        if (e.is(SyntaxKind::MemberSpecification)) {
            member_specification(SyntaxRef(e));
            continue;
        }
        using namespace syntax;
        MemberDeclaration(e).visit(Overloaded{
            [&](MemberDeclaration d) {
                context.not_yet(d, syntax_kind_subclause(d.kind()),
                                syntax_kind_name(d.kind()));
            },
            [&](MemberSimpleDeclaration d) { member_declaration(d); },
            [&](FunctionDefinition d) {
                context.not_yet(d, "class.mfct", "a member function");
            },
        });
    }
}

/*
 * [class.mem]/1:
 *
 *     member-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq_opt member-declarator-list_opt ';'
 *         ...
 */
void DeclarationRules::member_declaration(
    syntax::MemberSimpleDeclaration written)
{
    Optional<syntax::DeclSpecifierSeq> specifiers;
    OwnedArray<SyntaxElement> declarators;
    SyntaxElement first_declarator;
    for (SyntaxElement e : written.elements()) {
        if (e.is(SyntaxKind::DeclSpecifierSeq)) {
            specifiers = syntax::DeclSpecifierSeq(e);
        } else if (e.is(SyntaxKind::AttributeSpecifierSeq)) {
            context.not_yet(e, "dcl.attr.grammar", "an attribute");
            return;
        } else if (e.is(SyntaxKind::MemberDeclaratorList)) {
            first_declarator = e;
            for (SyntaxElement d : SyntaxRef(e).elements())
                if (!d.is(PreprocessingOpOrPunc::Comma))
                    declarators.append(d);
        } else if (!e.is(PreprocessingOpOrPunc::Semicolon)) {
            first_declarator = e;
            declarators.append(e);
        }
    }
    if (!specifiers) {
        context.not_yet(written, "class.mem",
                        "a member-declaration without decl-specifiers");
        return;
    }
    if (class_declaration(*specifiers, first_declarator))
        return;
    auto type = decl_specifier_seq(*specifiers);
    if (!type)
        return;
    if (!declarators.size()) {
        context.not_yet(written, "dcl.pre",
                        "a declaration without declarators");
        return;
    }
    for (SyntaxElement member : declarators) {
        if (member.is(SyntaxKind::MemberDeclarator)) {
            context.not_yet(member, "class.mem",
                            "a bit-field or a member with an initializer");
            continue;
        }
        auto meaning = declarator(member);
        if (!meaning)
            continue;
        if (meaning->function)
            context.not_yet(meaning->id, "class.mfct", "a member function");
        else
            data_member(meaning->id, *type);
    }
}

/* [class.mem]/3: a member-declarator of an object type declares a
   non-static data member */
Analysed<DataMember> DeclarationRules::data_member(SyntaxElement id, Type type)
{
    /* [class.mem]/15: "The type of a non-static data member shall not be
       an incomplete type" */
    if (!type.is_complete())
        return context.ill_formed(id, "class.mem",
                                  "a data member of an incomplete type");
    Name name = context.name(id);
    /* ([class.mem]/21 forbids the class's name only once it has a
       user-declared constructor: none is analysed yet) */
    /* [class.mem]/5: "A member shall not be declared twice in the
       member-specification" */
    if (context.scope().find(name))
        return context.ill_formed(id, "class.mem", "a member declared twice");
    return context.declare_data_member(context.location(id), name, type);
}

} // namespace cplusplus::sema2
