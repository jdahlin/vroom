/*
 * sema/scope-type.h: the type sema::Scope, ahead of SemanticAnalysis, which holds the
 * current one by value.  Inline definitions in sema/scope.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_SCOPE_TYPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_SCOPE_TYPE_H

#include "frontend/cplusplus/sema/declared-type.h"

namespace cplusplus::sema
{

/* [basic.scope]: a namespace, class, function or block whose names are
   looked up; index 0 is the global namespace */
class Scope : public Node
{
  public:
    /* the global scope */
    Scope() = default;
    /* 0 of the global scope and of an unnamed one */
    uint32_t name(const SemanticAnalysis &analysis) const;
    friend bool operator==(Scope a, Scope b)
    {
        return a.id == b.id;
    }
    bool global() const
    {
        return !id;
    }
    /* a default-constructed one is the global scope: nothing here reads
       the context for it */
    /* the scope this one is declared in; of the global scope, itself */
    Scope parent(const SemanticAnalysis &analysis) const;
    /* [basic.scope.namespace], the global scope included */
    bool namespace_scope(const SemanticAnalysis &analysis) const;
    /* [basic.scope.class] */
    bool class_scope(const SemanticAnalysis &analysis) const;
    /* this namespace scope, or the innermost namespace enclosing it */
    Scope innermost_namespace(const SemanticAnalysis &analysis) const;
    /* [namespace.def]/7: this scope, or where it is an inline namespace the
       nearest one enclosing it that is not */
    Scope outside_inline_namespaces(const SemanticAnalysis &analysis) const;
    bool inline_namespace(const SemanticAnalysis &analysis) const;
    /* whether inner is this scope or one nested in it */
    bool encloses(const SemanticAnalysis &analysis, Scope inner) const;
    /* [basic.link]/4 */
    bool within_unnamed_namespace(const SemanticAnalysis &analysis) const;
    /* [namespace.std]/1: namespace std of the global namespace */
    bool std_namespace(const SemanticAnalysis &analysis) const;
    /* [namespace.def]/7: scope or an element of its inline namespace set */
    bool in_inline_namespace_set_of(const SemanticAnalysis &analysis,
                                    Scope scope) const;

  protected:
    using Node::Node;

  private:
    friend class cplusplus::SemanticAnalysis;
    friend class Declared;
    friend class Namespace;
    friend class Class;
};

class ScopeDeclaration : public Scope
{
  public:
    /* [basic.scope.param], [basic.scope.temp] */
    void declare_parameter_scope() const;
    void declare_template_scope() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    ScopeDeclaration(SemanticAnalysis &context, EntityIndex made)
        : Scope(sema::indexed, made), writer(&context)
    {
    }
    Entity &record() const;
    SemanticAnalysis *writer{};
};

} // namespace cplusplus::sema

#endif
