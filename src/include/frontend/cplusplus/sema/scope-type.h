/*
 * sema/scope-type.h: the type sema::Scope, ahead of SemanticAnalysis, which holds the
 * current one by value.  Inline definitions in sema/scope.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_SCOPE_TYPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_SCOPE_TYPE_H

#include "frontend/cplusplus/sema/node-type.h"

namespace cplusplus
{

/* ---- name lookup ([basic.lookup]) ---- */
/* which declarations a lookup considers */
enum class LookupFilter : uint8_t {
    /* all ([basic.lookup]/1) */
    Any,
    /* [basic.lookup.elab]/1: "ignoring any non-type names that have
       been declared" */
    Types,
    /* [basic.lookup.qual]/1: "lookup of the name preceding that ::
       considers only namespaces, types, and templates whose
       specializations are types" */
    Scopes,
    /* [basic.lookup.udir]/1: "only namespace names are considered" */
    Namespaces,
    /* [over.match.oper]/3.2: "all member functions are ignored": the
       scopes of classes are not searched */
    NonMembers,
};

namespace sema
{

struct PriorDeclaration;
class NameBinding;
class Enumeration;

/* [basic.scope]: a namespace, class, function or block whose names are
   looked up; index 0 is the global namespace */
class Scope : public Node
{
  public:
    /* the global scope */
    Scope() = default;
    /* 0 of the global scope and of an unnamed one */
    uint32_t name() const;
    friend bool operator==(Scope a, Scope b)
    {
        return a.id == b.id;
    }
    bool is_global() const
    {
        return !id;
    }
    /* a default-constructed one is the global scope: nothing here reads
       the context for it */
    /* the scope this one is declared in; of the global scope, itself */
    Scope parent() const;
    /* [basic.scope.namespace], the global scope included */
    bool namespace_scope() const;
    /* [basic.scope.class] */
    bool class_scope() const;
    /* the entity it is, a namespace or a class: not for the global scope */
    Declared declared() const;
    /* the class it is, known to be one (also one given up after an error) */
    Class to_class() const;
    /* the class it is, none for a namespace */
    Optional<Class> as_class() const;
    /* the enumeration whose scope it is, none for another ([basic.scope.enum]) */
    Optional<Enumeration> as_enumeration() const;
    /* this namespace scope, or the innermost namespace enclosing it */
    Scope innermost_namespace() const;
    /* [namespace.def]/7: this scope, or where it is an inline namespace the
       nearest one enclosing it that is not */
    Scope outside_inline_namespaces() const;
    bool inline_namespace() const;
    /* whether inner is this scope or one nested in it */
    bool encloses(Scope inner) const;
    /* [basic.link]/4 */
    bool within_unnamed_namespace() const;
    /* [namespace.std]/1: namespace std of the global namespace */
    bool std_namespace() const;
    /* the entity bound to NAME directly in this scope, 0 when none */
    Optional<Declared> bound(uint32_t name) const;
    /* NAME is bound here by a using-declaration, not declared here */
    bool bound_by_using(uint32_t name) const;
    /* what NAME is bound to here and how: the declaration, the type name it
       hides, its access and whether a using-declaration introduced it */
    Optional<NameBinding> binding(uint32_t name) const;
    /* [basic.scope.hiding]/2: what NAME is in this scope as a type name,
       and what hides it */
    PriorDeclaration prior_declaration(uint32_t name) const;
    /* [basic.scope.hiding]/2: the class or enumeration name of this scope
       (declared in it, not through a using-declaration) that a variable,
       data member, function or enumerator of the name declared in this
       scope hides, in either order of the two declarations */
    Optional<Declared> hideable_type_name(uint32_t name) const;
    /* what NAME is bound to in this scope itself, as the filter sees it
       (none if nothing; [basic.lookup]) */
    Optional<Declared> find(uint32_t name, LookupFilter filter) const;
    /* [namespace.def]/7: scope or an element of its inline namespace set */
    bool in_inline_namespace_set_of(Scope scope) const;

  protected:
    using Node::Node;

  private:
    friend class cplusplus::SemanticAnalysis;
    friend class Declared;
    friend class cplusplus::Entities;
    friend class Namespace;
    friend class Class;
};

class ScopeDeclaration : public Scope
{
  public:
    /* [basic.scope.param], [basic.scope.temp] */
    void declare_parameter_scope() const;
    void declare_template_scope() const;
    /* not all its names are known from now on, for this subclause's reason
       (the first reason stays) */
    void declare_unknown_names(const char *subclause) const;
    /* a block scope: the scope whose names it may conflict with, and
       whether it is a function's parameter scope */
    void declare_block_scope(EntityIndex conflicts, bool parameters) const;

  private:
    friend class cplusplus::SemanticAnalysis;
    ScopeDeclaration(SemanticAnalysis &context, EntityIndex made)
        : Scope(sema::indexed, made), writer(&context)
    {
    }
    Entity &record() const;
    SemanticAnalysis *writer{};
};

} // namespace sema

} // namespace cplusplus

#endif
