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
class Scope;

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
    Scope enclosing() const;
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
struct ConstructorSteps;
class FunctionType;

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
    /* [class.mem.general]: declared by the implementation, not written */
    bool implicit() const;
    /* [dcl.fct]: its type, for the parameters and the result */
    FunctionType signature() const;
    /* [dcl.constexpr] */
    bool constexpr_function() const;
    /* [class.conv.ctor]: explicit */
    bool explicit_function() const;
    bool defaulted() const;

  private:
  protected:
    using Declared::Declared;

  private:
    friend struct ConstructorSteps;
    friend class cplusplus::SemanticAnalysis;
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

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/* [class.mem]: a non-static data member, or an unnamed bit-field */
struct DataMemberSteps;

class Field : public Declared
{
  public:
    Field() = default;
    friend bool operator==(Field a, Field b)
    {
        return a.id == b.id;
    }
    bool bit_field() const;
    /* [class.bit]/2: padding, and no member */
    bool unnamed_bit_field() const;
    bool mutable_member() const;
    /* [[no_unique_address]] */
    bool no_unique_address() const;
    /* [class.mem]: a default member initializer is written for it */
    bool has_default_initializer() const;

  private:
    friend struct DataMemberSteps;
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

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/* [basic.namespace] */
class Scope;

class Namespace : public Declared
{
  public:
    Namespace() = default;
    friend bool operator==(Namespace a, Namespace b)
    {
        return a.id == b.id;
    }
    /* [namespace.def]/7 */
    bool inline_namespace() const;
    /* [basic.scope]: a namespace is a scope */
    operator Scope() const;

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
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
    /* a default-constructed one is the global scope: nothing here reads
       the context for it */
    /* the scope this one is declared in; of the global scope, itself */
    Scope parent() const;
    /* [basic.scope.namespace], the global scope included */
    bool namespace_scope() const;
    /* [basic.scope.class] */
    bool class_scope() const;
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

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
    friend class Namespace;
    friend class Class;
};

/* [dcl.enum]: an enumerator */
class Enumerator : public Declared
{
  public:
    Enumerator() = default;
    friend bool operator==(Enumerator a, Enumerator b)
    {
        return a.id == b.id;
    }

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/* [dcl.struct.bind]: one name of a structured binding */
class StructuredBinding : public Declared
{
  public:
    StructuredBinding() = default;
    friend bool operator==(StructuredBinding a, StructuredBinding b)
    {
        return a.id == b.id;
    }

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/* [temp.variadic]: a pack with its elements */
class Pack : public Declared
{
  public:
    Pack() = default;
    friend bool operator==(Pack a, Pack b)
    {
        return a.id == b.id;
    }
    uint32_t size() const;

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/* an enumeration being declared; sema::Enum answers for one */
class Enumeration : public Declared
{
  public:
    Enumeration() = default;
    friend bool operator==(Enumeration a, Enumeration b)
    {
        return a.id == b.id;
    }

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/* [temp.res]: typename Q::name with Q dependent (no entity
   of the standard's) */
class DependentMember : public Declared
{
  public:
    DependentMember() = default;
    friend bool operator==(DependentMember a, DependentMember b)
    {
        return a.id == b.id;
    }

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/* [ext:clang_type_traits]: a transformation of a dependent type */
class TypeTransformation : public Declared
{
  public:
    TypeTransformation() = default;
    friend bool operator==(TypeTransformation a, TypeTransformation b)
    {
        return a.id == b.id;
    }

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/* [temp.dep.constexpr]: a value-dependent template argument */
class DependentValue : public Declared
{
  public:
    DependentValue() = default;
    friend bool operator==(DependentValue a, DependentValue b)
    {
        return a.id == b.id;
    }

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/* [temp.dep.type]: a dependent type known only as written */
class DependentWritten : public Declared
{
  public:
    DependentWritten() = default;
    friend bool operator==(DependentWritten a, DependentWritten b)
    {
        return a.id == b.id;
    }

  protected:
    using Declared::Declared;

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
    void declare_type(QualifiedType declared) const;
    void declare_access(Access declared) const;
    void declare_linkage(Entity::Linkage declared) const;
    /* [dcl.inline]; an inline namespace, [namespace.def] */
    void declare_inline() const;
    /* [dcl.constexpr]; immediate: [dcl.consteval] */
    void declare_constexpr(bool immediate = false) const;
    void define() const;

  protected:
    Declaring(SemanticAnalysis &context, EntityIndex made)
        : Handle(context, made), writer(&context)
    {
    }
    Entity &record() const;
    SemanticAnalysis *writer{};

  private:
    friend class cplusplus::SemanticAnalysis;
};

class FunctionDeclaration : public Declaring<Function>
{
  public:
    void declare_exceptions(const ExceptionSpecification &declared) const;
    /* [class.mfct.non.static]: it has `this`, qualified as written */
    void declare_nonstatic_member(Qualifiers cv = {},
                                  RefQualifier ref = RefQualifier::None) const;
    /* [class.ctor], [class.dtor] */
    void declare_special_member(Entity::SpecialMember which) const;
    /* [over.oper] */
    void declare_operator(PreprocessingOpOrPunc op) const;
    void declare_operator() const;
    void declare_explicit(bool is_explicit) const;
    /* [dcl.fct.def.delete] */
    void declare_deleted(bool is_deleted) const;
    /* [special]: declared and defined by the implementation, inline */
    void define_implicitly() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

/* a variable; a Field once declare_nonstatic_member has made it one */
class VariableDeclaration : public Declaring<Variable>
{
  public:
    void declare_nonstatic_member() const;
    /* its number among the class's members ([class.mem]) */
    void declare_field_number(uint32_t number) const;
    /* [basic.stc.auto] */
    void declare_automatic() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

class TypedefDeclaration : public Declaring<Typedef>
{
  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

class NamespaceDeclaration : public Declaring<Namespace>
{
  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

class ScopeDeclaration : public Declaring<Scope>
{
  public:
    /* [basic.scope.param], [basic.scope.temp] */
    void declare_parameter_scope() const;
    void declare_template_scope() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

class StructuredBindingDeclaration : public Declaring<StructuredBinding>
{
  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

class PackDeclaration : public Declaring<Pack>
{
  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

class EnumerationDeclaration : public Declaring<Enumeration>
{
  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

class DependentValueDeclaration : public Declaring<DependentValue>
{
  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

class DependentWrittenDeclaration : public Declaring<DependentWritten>
{
  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

/* [temp]: a template, by its record; records are complete when added */
class Template
{
  public:
    Template() = default;
    TemplateRef ref() const
    {
        return id;
    }
    friend bool operator==(Template a, Template b)
    {
        return a.id == b.id;
    }
    EntityIndex entity() const;
    EntityIndex name() const;
    /* [temp.pre]: a class template, an alias template */
    bool class_template() const;
    bool alias_template() const;
    uint32_t parameter_count() const;
    /* the template-declaration, and the one that defines it, if any */
    SyntaxRef declaration() const;
    SyntaxRef definition() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    Template(const SemanticAnalysis &context, TemplateRef record)
        : analysis(&context), id(record)
    {
    }
    const SemanticAnalysis *analysis{};
    TemplateRef id;
};

/* [temp.spec]: a specialization, by its instantiation record */
class Specialization
{
  public:
    Specialization() = default;
    InstantiationRef ref() const
    {
        return id;
    }
    friend bool operator==(Specialization a, Specialization b)
    {
        return a.id == b.id;
    }
    /* what it declares, and the template it is a specialization of */
    EntityIndex entity() const;
    EntityIndex template_entity() const;
    uint32_t argument_count() const;
    /* [temp.expl.spec] */
    bool explicit_specialization() const;
    bool defined() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    Specialization(const SemanticAnalysis &context, InstantiationRef record)
        : analysis(&context), id(record)
    {
    }
    const SemanticAnalysis *analysis{};
    InstantiationRef id;
};

} // namespace cplusplus::sema

#endif
