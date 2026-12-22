/*
 * declaration.h: [basic.pre], [dcl.pre] the semantic model's declared
 * entities (doc/PLAN-sema2.md): the base of each entity's class.  One
 * Declaration stands for the entity all its declarations declare.
 */
#pragma once

#include "handle.h"
#include "name.h"
#include "location.h"

namespace cplusplus::sema2
{

class Class;
class DataMember;
struct MemberAssertion;
struct BaseUsing;
class Enumeration;
class Enumerator;
class Function;
class Specialization;
class Namespace;
class Scope;
class Template;
class Type;
enum class TemplateParameterKind : uint8_t;
struct TemplateParameter;
class Variable;

/* [temp.param]: where a template-parameter is: `depth` the number of
   template-heads enclosing its own, `index` its place in its own
   ([temp.param]/1's order); the identity a parameter keeps after its name
   is gone (a redeclaration may rename it, [temp.over.link]/6) */
struct TemplateParameterPosition {
    uint16_t depth = 0;
    uint16_t index = 0;
    constexpr uint32_t packed() const
    {
        return uint32_t{depth} << 16 | index;
    }
    static constexpr TemplateParameterPosition unpacked(uint32_t packed)
    {
        return {.depth = static_cast<uint16_t>(packed >> 16),
                .index = static_cast<uint16_t>(packed & 0xffff)};
    }
    friend constexpr bool operator==(TemplateParameterPosition,
                                     TemplateParameterPosition) = default;
};

/* [basic.pre]/3: the kinds of entity the model declares so far */
enum class DeclarationKind : uint8_t {
    Function,          /* [dcl.fct] */
    Variable,          /* [basic.pre]/6 */
    Namespace,         /* [basic.namespace] */
    Template,          /* [temp.pre] */
    Class,             /* [class.pre] */
    DataMember,        /* [class.mem]: a non-static data member */
    TemplateParameter, /* [temp.param] */
    TypeAlias,         /* [dcl.typedef]: a typedef-name */
    Enumeration,       /* [dcl.enum] */
    Enumerator,        /* [dcl.enum]/2 */
    /* [namespace.udecl]/1, [enum.udecl]/2: a name a using-declarator or a
       using-enum-declaration introduces into a scope, for another
       declaration; lookup finds that declaration, and it is no member of
       the scope's list */
    Using,
    /* [dcl.pre]/6: a class template's static_assert whose condition
       depends on its parameters: declares nothing, and is checked in each
       specialization */
    StaticAssert,
    /* [namespace.udecl]: a class template's using-declarator of a base
       class, looked up again in each specialization */
    BaseUsing,
};

/* [class.access]/1: a member's access */
enum class MemberAccess : uint8_t {
    Public = 1,
    Protected = 2,
    Private = 4,
};

class Declaration : public Handle<DeclarationIndex>
{
    SEMA2_HANDLE_OPTIONAL(Declaration)
    Declaration(const Storage &storage, DeclarationIndex record)
        : Handle<DeclarationIndex>(storage, record)
    {
    }
    DeclarationKind kind() const;
    /* [basic.pre]/5: the name its declarations introduce */
    Name name() const;
    /* the declarator-id of its first declaration */
    Location where() const;
    /* [temp.inst]/3: of a member of a class template specialization (a
       function, variable or member template), the template's member it is
       instantiated from */
    Optional<Declaration> instantiated_from() const;
    /* [temp.dep.type]/1: declared in a template's definition: what it is
       is known in an instantiation alone (not of the declarations an
       instantiated body makes) */
    bool is_pattern() const;
    /* [basic.def]/2: one of its declarations is a definition */
    bool is_defined() const;
    /* [basic.link]/2.2: of a function or variable, "the entity it denotes
       can be referred to by names from other scopes in the same
       translation unit" alone */
    bool has_internal_linkage() const;
    /* [dcl.link]/1: a function or variable declared with C language
       linkage */
    bool has_c_language_linkage() const;
    /* [class.access]/1: a class member's access (a member of no class:
       public), and whether an access-specifier gave it ([class.access]/2:
       else the class-key's default) */
    MemberAccess member_access() const;
    bool access_written() const;
    /* [basic.scope.namespace]/1: the declarative region it is a member
       of */
    Scope scope() const;
    /* the entity as its own class, when it is of that kind */
    Optional<Function> as_function() const;
    Optional<Variable> as_variable() const;
    Optional<Namespace> as_namespace() const;
    Optional<Template> as_template() const;
    Optional<Class> as_class() const;
    Optional<DataMember> as_data_member() const;
    Optional<MemberAssertion> as_static_assert() const;
    Optional<BaseUsing> as_base_using() const;
    Optional<Enumeration> as_enumeration() const;
    Optional<Enumerator> as_enumerator() const;
    /* [dcl.typedef]/1: the type a typedef-name names */
    Optional<Type> as_type_alias() const;
    /* [temp.param]: the kind of the template-parameter it is */
    Optional<TemplateParameterKind> as_template_parameter() const;
    /* [namespace.memdef]/3: declared by a friend alone, so no lookup
       finds it */
    bool is_hidden() const;
    /* [temp.param]: where the template-parameter it is stands */
    Optional<TemplateParameterPosition> template_parameter_position() const;
    /* [temp.param]: the template-parameter it is, of a template
       parameter's declaration */
    TemplateParameter template_parameter() const;
};

} // namespace cplusplus::sema2
