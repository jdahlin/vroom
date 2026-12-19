/*
 * sema/declared-type.h: the handles of what a declaration introduces.  Each is
 * a small value, the context and the index of a record (passed by value;
 * records store the index), and each is made where the declaration is
 * analysed, or by a check of the record's kind, so a function taking one
 * checks nothing.  The conventions, sema::Class's too:
 *
 *  - as_X(e) is an Optional<sema::X>, none where e is not one;
 *  - X_of(e) is e's sema::X where the caller knows it is one, checked;
 *  - new_X(...) makes the entity and gives its handle;
 *  - a handle is an EntityIndex wherever one is taken, never the reverse;
 *  - an Optional handle converts to nothing on its own.
 *
 * Here what every one has; each kind's is in its own header (function.h,
 * variable.h, ...).  Inline definitions in sema/declared.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_DECLARED_TYPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_DECLARED_TYPE_H

#include "frontend/cplusplus/sema/ambient.h"
#include "frontend/cplusplus/sema/node-type.h"

namespace cplusplus
{
class SemanticAnalysis;
} // namespace cplusplus

namespace cplusplus::sema
{

class Class;
class ClassDeclaration;
class DependentEntity;
class DependentMember;
class DependentValue;
class DependentValueDeclaration;
class DependentWritten;
class DependentWrittenDeclaration;
class Enumeration;
class EnumerationDeclaration;
class Enumerator;
class EnumeratorDeclaration;
class Field;
class Function;
class FunctionDeclaration;
class FunctionType;
class Namespace;
class NamespaceDeclaration;
class Pack;
class PackDeclaration;
class Scope;
class ScopeDeclaration;
class Specialization;
class StructuredBinding;
class StructuredBindingDeclaration;
class Template;
class Typedef;
class TypedefDeclaration;
class TypeTransformation;
class Variable;
class VariableDeclaration;
class Declared;

} // namespace cplusplus::sema

namespace cplusplus
{
/* a handle of no entity holds index 0; a Scope does not: 0 is the global
   namespace */
template <> inline constexpr bool zero_is_none<sema::Declared> = true;
template <> inline constexpr bool zero_is_none<sema::Enumeration> = true;
template <> inline constexpr bool zero_is_none<sema::Enumerator> = true;
template <> inline constexpr bool zero_is_none<sema::Field> = true;
template <> inline constexpr bool zero_is_none<sema::Function> = true;
template <> inline constexpr bool zero_is_none<sema::Namespace> = true;
template <> inline constexpr bool zero_is_none<sema::Pack> = true;
template <> inline constexpr bool zero_is_none<sema::Specialization> = true;
template <> inline constexpr bool zero_is_none<sema::StructuredBinding> = true;
template <> inline constexpr bool zero_is_none<sema::Typedef> = true;
template <> inline constexpr bool zero_is_none<sema::TypeTransformation> = true;
template <> inline constexpr bool zero_is_none<sema::Variable> = true;
template <> inline constexpr bool zero_is_none<sema::Class> = true;
template <> inline constexpr bool zero_is_none<sema::DependentEntity> = true;
template <> inline constexpr bool zero_is_none<sema::DependentMember> = true;
template <> inline constexpr bool zero_is_none<sema::DependentValue> = true;
template <> inline constexpr bool zero_is_none<sema::DependentWritten> = true;
} // namespace cplusplus

namespace cplusplus::sema
{

/* [temp.dep.constexpr]: a record that makes an expression value-dependent
   and no declaration introduces: a template's own parameter (an entity of
   Entity::Kind::None), a function parameter of a dependent type, a pack, or a
   value-dependent argument.  Made only by the analysis's lookups
   (value_parameter_named, dependent_entity_named) */
class DependentEntity : public Node
{
  public:
    DependentEntity() = default;
    friend bool operator==(DependentEntity a, DependentEntity b)
    {
        return a.id == b.id;
    }

  private:
    friend class cplusplus::SemanticAnalysis;
    DependentEntity(Indexed, EntityIndex entity_index)
        : Node(indexed, entity_index)
    {
    }
};

/* [basic.link]/2 */
using Linkage = Entity::Linkage;

/* what every declared entity has */
class Declared : public Node
{
  public:
    Declared() = default;
    friend bool operator==(Declared a, Declared b)
    {
        return a.id == b.id;
    }
    uint32_t name() const;
    /* the class, namespace, function or block it is declared in */
    Scope enclosing() const;
    /* the class it is, known to be one (also one given up after an error) */
    Class to_class() const;
    /* the class it is, none for any other entity */
    Optional<Class> as_class() const;
    QualifiedType type() const;
    /* [class.access]: a member's */
    Access access() const;
    bool defined() const;
    /* the chain of its declarations: 0 when it has none, else the first,
       each followed by next_declaration (0 at the end) */
    DeclarationIndex first_declaration() const;
    DeclarationIndex next_declaration(DeclarationIndex declaration) const;
    /* the syntax of one of them */
    SyntaxRef declaration_node(DeclarationIndex declaration) const;
    /* the function whose definition a block-scope entity is declared in, 0
       for an entity not in a function */
    Optional<Function> enclosing_function() const;
    /* [impl.clang] (clang's VisibleNoLinkage): whether a local class or
       closure type (or a class nested in one) is named in other translation
       units */
    bool visible_local_class() const;
    /* [dcl.typedef]/1: a typedef-name, class or enumeration: what a type is
       named by */
    bool names_type() const;
    /* what kind of declaration it is */
    bool is_held_name() const;
    bool is_enumerator() const;
    bool is_enumeration() const;
    bool is_class() const;
    bool is_typedef() const;
    bool is_namespace() const;
    bool is_template() const;
    /* [basic.scope.hiding]/2: a variable, function or enumerator: what
       hides a class or enumeration name declared with it */
    bool hides_type_name() const;
    /* [basic.link]/2 */
    Entity::Linkage linkage_of_name() const;
    /* the class or enumeration this variable, function or enumerator
       hides ([basic.scope.hiding]/2), none if it hides none */
    Optional<Declared> hidden_type() const;

  protected:
    using Node::Node;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/*
 * An entity new_X has just made: the facts its declaration gives it are
 * recorded through this handle.  A handle found later only answers.
 */
template <typename Handle> class Declaring : public Handle
{
  public:
    /* what every kind of declaration may record; the rest is its own
       declaration handle's */
    void declare_type(QualifiedType declared) const;
    void declare_access(Access declared) const;
    void declare_linkage(Entity::Linkage declared) const;
    void define() const;
    /* the class or enumeration a friend, block or enumerator declaration
       hides ([basic.scope.hiding]/2) */
    void declare_hidden_type(EntityIndex hidden) const;
    /* one more declaration of it, at NODE */
    void add_declaration(SyntaxRef node) const;
    /* its name bound in SCOPE (the scope's one binding of the name) */
    void bind_in(Scope scope) const;

  protected:
    Declaring(SemanticAnalysis &context, EntityIndex made)
        : Handle(sema::indexed, made), writer(&context)
    {
    }
    Entity &record() const;
    SemanticAnalysis *writer{};
};

/* a held name or another declared entity whose reasons are recorded */
class DeclaredDeclaration : public Declaring<Declared>
{
  public:
    /* why a declaration that held the name was refused */
    void declare_held_because(const char *subclause) const;
    /* a name that member function templates hold: no entity of its own */
    void declare_held_by_template() const;
    /* the overload set of a friend or block declaration's entity */
    void declare_next_overload(EntityIndex next) const;
    /* [basic.link]/4.3 */
    void declare_unnamed_type_linkage(bool unnamed) const;
    /* [dcl.typedef]/9: the name an unnamed class has for linkage */
    void declare_linkage_name(uint32_t name) const;
    void declare_exceptions(const ExceptionSpecification &declared) const;
    void declare_inline() const;
    void declare_constexpr(bool immediate) const;
    /* its parameters name a template argument */
    void declare_argument_bound(bool bound) const;
    /* [basic.stc.auto]/1 */
    void declare_automatic(bool automatic) const;
    /* [dcl.link]/5 */
    void declare_c_language_linkage() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

} // namespace cplusplus::sema

#endif
