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
 * Included by sema.h above semantic_analysis; inline definitions in
 * sema/declared.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_DECLARED_TYPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_DECLARED_TYPE_H

namespace cplusplus
{
class SemanticAnalysis;
}

namespace cplusplus::sema
{

/* what every declared entity has */
class Declared
{
  public:
    Declared() = default;
    EntityIndex index() const
    {
        return id;
    }
    operator EntityIndex() const
    {
        return id;
    }
    uint32_t name() const;
    /* the class, namespace, function or block it is declared in */
    EntityIndex enclosing() const;
    QualifiedType type() const;
    /* [class.access]: a member's */
    Access access() const;
    bool defined() const;

  protected:
    Declared(const SemanticAnalysis &context, EntityIndex entity_index)
        : analysis(&context), id(entity_index)
    {
    }
    const Entity &entity() const;
    const SemanticAnalysis *analysis{};
    EntityIndex id;
};

/* [dcl.fct]: a function, a member function or a specialization of a
   function template */
class Function : public Declared
{
  public:
    Function() = default;
    friend bool operator==(Function a, Function b)
    {
        return a.id == b.id;
    }
    bool member() const;
    bool nonstatic_member() const;
    /* [class.ctor], [class.dtor] */
    bool constructor() const;
    bool destructor() const;
    /* [dcl.fct.def.delete], [dcl.fct.def.default] */
    bool deleted() const;
    bool defaulted() const;

  private:
  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/*
 * A function new_function has just made: the facts its declaration gives it,
 * recorded here.  A Function found later only answers.
 */
class FunctionDeclaration : public Function
{
  public:
    void declare_type(QualifiedType declared) const;
    void declare_access(Access declared) const;
    void declare_linkage(Entity::Linkage declared) const;
    void declare_exceptions(const ExceptionSpecification &declared) const;
    /* [class.mfct.non.static]: it has `this`, qualified as written */
    void declare_nonstatic_member(Qualifiers cv = {},
                                  RefQualifier ref = RefQualifier::None) const;
    /* [class.ctor], [class.dtor] */
    void declare_special_member(Entity::SpecialMember which) const;
    /* [over.oper] */
    void declare_operator(PreprocessingOpOrPunc op) const;
    void declare_operator() const;
    /* [dcl.inline] */
    void declare_inline() const;
    /* [dcl.constexpr]; immediate: [dcl.consteval] */
    void declare_constexpr(bool immediate = false) const;
    void declare_explicit(bool is_explicit) const;
    /* [dcl.fct.def.delete] */
    void declare_deleted(bool is_deleted) const;
    void define() const;
    /* [special]: declared and defined by the implementation, inline */
    void define_implicitly() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    FunctionDeclaration(SemanticAnalysis &context, EntityIndex made)
        : Function(context, made), writer(&context)
    {
    }
    Entity &record() const;
    SemanticAnalysis *writer{};
};

/* [basic.pre]/6: a variable or a static data member */
class Variable : public Declared
{
  public:
    Variable() = default;
    friend bool operator==(Variable a, Variable b)
    {
        return a.id == b.id;
    }
    bool static_member() const;
    /* [basic.scope.param]: it is a function's parameter */
    bool parameter() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declared::Declared;
};

/* [class.mem]: a non-static data member, or an unnamed bit-field */
class Field : public Declared
{
  public:
    Field() = default;
    friend bool operator==(Field a, Field b)
    {
        return a.id == b.id;
    }
    bool bit_field() const;
    bool mutable_member() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declared::Declared;
};

/* [dcl.typedef]: a typedef-name or alias */
class Typedef : public Declared
{
  public:
    Typedef() = default;
    friend bool operator==(Typedef a, Typedef b)
    {
        return a.id == b.id;
    }

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declared::Declared;
};

/* [basic.namespace] */
class Namespace : public Declared
{
  public:
    Namespace() = default;
    friend bool operator==(Namespace a, Namespace b)
    {
        return a.id == b.id;
    }

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declared::Declared;
};

/* [basic.scope]: a namespace, class, function or block whose names are
   looked up; index 0 is the global namespace */
class Scope : public Declared
{
  public:
    Scope() = default;
    friend bool operator==(Scope a, Scope b)
    {
        return a.id == b.id;
    }
    bool global() const
    {
        return !id;
    }

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declared::Declared;
};

} // namespace cplusplus::sema

#endif
