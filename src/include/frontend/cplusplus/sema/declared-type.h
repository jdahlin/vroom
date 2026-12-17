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

namespace cplusplus
{
class SemanticAnalysis;
} // namespace cplusplus

namespace cplusplus::sema
{

class Class;
class ClassDeclaration;
class DependentMember;
class DependentValue;
class DependentValueDeclaration;
class DependentWritten;
class DependentWrittenDeclaration;
class Enumeration;
class EnumerationDeclaration;
class Enumerator;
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

/*
 * One entity of the analysis's table, of a kind not yet told: what every
 * handle is.  entity_ref() makes one of any index, 0 for none, and claims
 * nothing; as_X() narrows it.
 */
class EntityRef
{
  public:
    EntityRef() = default;
    EntityIndex index() const
    {
        return id;
    }
    operator EntityIndex() const
    {
        return id;
    }
    explicit operator bool() const
    {
        return static_cast<bool>(id);
    }
    friend bool operator==(EntityRef a, EntityRef b)
    {
        return a.id == b.id;
    }
    Optional<Class> as_class() const;
    Optional<Function> as_function() const;
    Optional<Variable> as_variable() const;
    /* none where there is no entity: not the global scope */
    Optional<Scope> as_scope() const;

  protected:
    friend class cplusplus::SemanticAnalysis;
    EntityRef(const SemanticAnalysis &context, EntityIndex entity_index)
        : analysis(&context), id(entity_index)
    {
    }
    const Entity &entity() const;
    const SemanticAnalysis *analysis{};
    EntityIndex id;
};

/* what every declared entity has */
class Declared : public EntityRef
{
  public:
    Declared() = default;
    uint32_t name() const;
    /* the class, namespace, function or block it is declared in */
    Scope enclosing() const;
    QualifiedType type() const;
    /* [class.access]: a member's */
    Access access() const;
    bool defined() const;

  protected:
    using EntityRef::EntityRef;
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

  protected:
    Declaring(SemanticAnalysis &context, EntityIndex made)
        : Handle(context, made), writer(&context)
    {
    }
    Entity &record() const;
    SemanticAnalysis *writer{};
};

} // namespace cplusplus::sema

#endif
