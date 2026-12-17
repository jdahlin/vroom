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

/* what every handle is: one entity of the analysis's table */
/* how a handle is made from its entity's index */
struct Indexed {};
inline constexpr Indexed indexed{};

class Node
{
  public:
    Node() = default;
    EntityIndex index() const
    {
        return id;
    }
    operator EntityIndex() const
    {
        return id;
    }

  protected:
    Node(Indexed, EntityIndex entity_index) : id(entity_index)
    {
    }
    const Entity &entity(const SemanticAnalysis &analysis) const;
    EntityIndex id;
};

/* what every declared entity has */
class Declared : public Node
{
  public:
    Declared() = default;
    friend bool operator==(Declared a, Declared b)
    {
        return a.id == b.id;
    }
    uint32_t name(const SemanticAnalysis &analysis) const;
    /* the class, namespace, function or block it is declared in */
    Scope enclosing(const SemanticAnalysis &analysis) const;
    QualifiedType type(const SemanticAnalysis &analysis) const;
    /* [class.access]: a member's */
    Access access(const SemanticAnalysis &analysis) const;
    bool defined(const SemanticAnalysis &analysis) const;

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

  protected:
    Declaring(SemanticAnalysis &context, EntityIndex made)
        : Handle(sema::indexed, made), writer(&context)
    {
    }
    Entity &record() const;
    SemanticAnalysis *writer{};
};

} // namespace cplusplus::sema

#endif
