/*
 * declarations.h: the rules of [dcl] (doc/PLAN-sema2.md).
 */
#pragma once

#include "../../context/context.h"
#include "../../model/template.h"
#include "../../syntax/syntax.h"
#include "attributes.h"

namespace cplusplus::sema2
{

class QualifiedRegion;

class DeferredAccessCheck;
class Substitution;
struct Qualifier;

class InitializationRules;

/* [dcl.meaning]: what a declarator declares, so far a name or "D1 ( )", a
   function of no parameters */
struct DeclaratorMeaning {
    SyntaxElement id; /* [dcl.meaning]/1: the declarator-id */
    /* [dcl.meaning]/4: the type the declarator gives its declarator-id;
       a function's return type when `function` */
    Type type;
    bool function = false; /* [dcl.fct]/1 */
    /* [dcl.fct]/3: a function's parameter-type-list */
    FunctionParameters parameters;
    /* [dcl.fct]/1: its cv-qualifier-seq, or its ref-qualifier without
       one, as written */
    SyntaxElement object_cv_written;
    /* [dcl.meaning]/1: the attribute-specifier-seq after a declarator-id
       that no parameters-and-qualifiers follows: of the entity, whose
       kind its declaration decides (entity_attributes) */
    SyntaxElement attributes;
    /* [ext:gnu_attributes]: what the declarator's attributes, and once
       entity_attributes has read them the declaration's, ask of it */
    AttributeEffects effects;

    /* [dcl.attr.grammar]/5: what the declaration's leading attributes
       appertain to for this declarator: a function, or a variable (of a
       class: `member`, a data member when not static) */
    AttributeSubject declared(bool member, bool static_) const
    {
        if (function || type.as_function_type())
            return AttributeSubject::Function;
        if (member && !static_)
            return AttributeSubject::DataMember;
        return AttributeSubject::Variable;
    }
    /* [dcl.fct]/2: `type` is a trailing-return-type's */
    bool trailing_return = false;
    /* [dcl.fct]/21, [temp.param]/17: it declares a parameter pack */
    bool pack = false;
    /* [dcl.decl]/4: a function's trailing requires-clause */
    Optional<Expression> trailing_requires_clause;
};

/* [dcl.attr.grammar]/5: the attributes of the entity a declarator
   declares: its declaration's `leading` ones, those among the
   decl-specifiers (`specified`), those after its declarator-id and those
   after its declarator, `gnu`: `meaning` with what they ask for in its
   effects, and a machine mode's type */
Analysed<DeclaratorMeaning>
entity_attributes(Context &context, SyntaxElement leading,
                  const AttributeEffects &specified, SyntaxElement gnu,
                  DeclaratorMeaning meaning, AttributeSubject subject);

/* [dcl.type.simple]/3: the simple-type-specifier keywords of a
   decl-specifier-seq as a multiset ("freely intermixed ... in any order":
   only how often each keyword appears matters) */
class SimpleTypeKeywords
{
  public:
    /* false: a keyword no row of Table 14 has */
    bool add(StandardKeyword keyword);
    /* [ext:gnu_int128] __int128 (a row's keyword), [ext:clang_float16]
       _Float16 and __bf16 (each a type alone); false: another */
    bool add(ExtensionKeyword keyword);
    /* [ext:gnu_complex]: _Complex is among them, type() the type of its
       parts */
    bool is_complex() const
    {
        return complexes != 0;
    }
    /* Table 14: the type of the row the keywords are, if one is */
    Optional<FundamentalType> type() const;

  private:
    /* each keyword's count in a 2-bit field (long long: two) */
    uint32_t key = 0;
    /* the keywords that are a type alone, and how many were written */
    FundamentalType alone = FundamentalType::None;
    uint8_t alone_count = 0;
    uint8_t complexes = 0;
};

/* [dcl.enum]/5: an enumerator's value and the type it has before the
   closing brace, the value kept as the model keeps one of that type (a
   signed one sign-extended) */
struct EnumeratorValue {
    ConstantValue value;
    FundamentalType type = FundamentalType::Int;
    /* [temp.dep.constexpr]: not known in a template, and what an
       instantiation finds it from (none: the previous one's) */
    bool dependent = false;
    Optional<Expression> initializer = none_value;
};

/* [dcl.constexpr]: constexpr or consteval, or neither, and where it is
   written */
struct ConstexprSpecifier {
    ConstexprKind kind = ConstexprKind::None;
    SyntaxElement at;
};

/* [dcl.stc]/1: the storage-class-specifier, or none (thread_local is
   refused), and where it is written */
enum class StorageClass : uint8_t { None, Static, Extern, Mutable };
struct StorageClassSpecifier {
    StorageClass kind = StorageClass::None;
    SyntaxElement at;
};

/* [dcl.spec]: the decl-specifiers that are no type-specifier and that
   analysis has rules for */
struct DeclSpecifiers {
    /* [dcl.typedef] */
    bool typedef_ = false;
    /* [dcl.constexpr] */
    ConstexprSpecifier constexpr_;
    /* [dcl.constinit]: constinit, where it is written */
    SyntaxElement constinit_;
    /* [dcl.stc] */
    StorageClassSpecifier storage;
    /* [dcl.pre]/2: the declaration's attribute-specifier-seq, which
       appertains to each entity its declarators declare (checked with
       each) */
    SyntaxElement attributes;
    /* [dcl.inline]/1: inline, where it is written */
    SyntaxElement inline_;
    /* [dcl.fct.spec]/2: virtual, where it is written */
    SyntaxElement virtual_;
    /* [class.friend]: friend, where it is written */
    SyntaxElement friend_;
    /* no type-specifier, only function-specifiers: a constructor's or
       destructor's ([class.ctor]/1, [class.dtor]/1) */
    bool typeless = false;
    /* [dcl.fct.spec]/3: explicit, where it is written */
    SyntaxElement explicit_;
    /* [dcl.fct.spec]/4: explicit ( constant-expression ): false, or
       value-dependent */
    bool explicit_false = false;
    Optional<Expression> explicit_condition;
    /* [dcl.spec.auto]/1: where auto was written, when the
       declaration may have one (a simple-declaration's variables) */
    bool placeholder_allowed = false;
    /* [dcl.type.class.deduct]/1: `placeholder` may be a class template's
       name (a variable's type, a new-expression's) */
    bool class_template_allowed = false;
    /* [basic.stc.thread]: thread_local, __thread or _Thread_local, where it
       is written, in a declaration that may have it */
    bool thread_allowed = false;
    SyntaxElement thread_;
    ThreadStorage thread_storage() const;
    SyntaxElement placeholder;
    /* [dcl.type.auto.deduct]/6: its type-constraint, if any */
    SyntaxElement type_constraint;
    /* [dcl.spec.auto]/7: the type the first declarator deduced
       (each declarator is analysed through a const view of these) */
    mutable Optional<Type> first_deduced;
    mutable SyntaxElement first_id;
    /* [ext:gnu_attributes]: what GNU's attributes among the specifiers ask
       of each entity declared */
    AttributeEffects effects;
    /* ... aligned of the typedef-name the type is */
    uint32_t alias_alignment = 0;
    /* [class.union.anon]: a declaration that may be one of an anonymous
       union, and the class-specifier when it is */
    bool anonymous_allowed = false;
    SyntaxElement anonymous;
};

/* [class.virtual]: what a member function's declaration says of its
   virtualness: the virtual specifier, and the virt-specifiers override
   and final ([class.mem]/1) */
struct VirtualSpecifiers {
    SyntaxElement virtual_, override_, final_;
    /* [class.mem]/1: pure-specifier */
    SyntaxElement pure;
    /* [dcl.fct.def.delete]/1 */
    bool deleted_body = false;
};

/* [class.mem]/6: a member function's body, analysed once its class is
   complete (the declaration's analysis is done; the body is kept as the
   grammar's production) */
/* [class.pre]/1: class-key ::= class | struct | union (none: another
   keyword) */
Optional<ClassKey> class_key(SyntaxElement keyword);

struct MemberFunctionBody {
    Function function;
    FunctionParameters parameters;
    syntax::FunctionBody body;
    /* [class.friend]/7: a friend defined in a class is in its lexical
       scope, which its function's scope (the namespace) is not */
    Optional<Scope> lexical;
};

/* [class.mem]/10: a default member initializer, analysed once its class
   is complete ([class.mem]/6) */
struct DeferredInitializer {
    DataMember member;
    syntax::BraceOrEqualInitializer initializer;
};

/* [class.mem]/6: a member's or a friend's noexcept-specifier, analysed once
   the class is complete: its constant-expression, in its declarator's
   function parameter scope, `object` the type of `*this` there */
struct DeferredException {
    ExceptionSpecificationIndex specification;
    SyntaxElement argument;
    Scope parameters;
    Optional<Type> object;
    /* a friend, `later` its parameters, declared before: it must have the
       specification of `earlier` */
    SyntaxElement id;
    Optional<Function> earlier;
    FunctionParameters later;
};

/* whose declarator is analysed: a member's own, in its class, or a friend's;
   Other a typedef-name's too */
enum class DeclaratorOf : uint8_t {
    Other,
    Friend,
    NonStaticMember,
    StaticMember,
};

/* [class.mem]/7: a member's default argument, analysed once its class is
   complete; `where` its parameter's */
struct DeferredDefault {
    Location where;
    SyntaxElement initializer;
};

/* [temp.param]: the position of the next parameter of the template-head
   being read in the scope `current`, after `parameters` */
TemplateParameterPosition
next_template_position(Scope current,
                       const ScratchFrame<TemplateParameter> &parameters);
/* [dcl.type.auto.deduct]/4: `p` with `u` in the place of its placeholder */
Type with_placeholder(Context &context, Location at, Type p, Type u);

class Substitution;

/* [stmt.ranged]/1: what a for-range-declaration declares */
struct RangeDeclaration {
    SyntaxElement id;
    Type type;
    /* the type has a placeholder to deduce */
    bool placeholder = false;
    bool constexpr_ = false;
};

/* a variable a statement declares with an initializer it has analysed
   already (`id` its declarator-id, empty for an instantiation's and one
   for exposition only) */
struct NamedDeclaration {
    Location at;
    SyntaxElement id;
    Name name;
    Type type;
    bool placeholder = false;
    bool constexpr_ = false;
};

class DeclarationRules
{
  public:
    /* [class.virtual] of a class template specialization's member function,
       as `pattern` is declared */
    /* [dcl.fct.def.general]/2: neither the return type nor a parameter's of
       a function being defined is abstract */
    static Checked signature_not_abstract(Context &context, Function function);
    static Checked return_type_complete(Context &context, Function function);
    static Checked instantiated_virtual_function(Context &context, Function f,
                                                 Class of, Function pattern);
    /* [class.virtual]/2: whether `f`, a member of `of`, overrides one */
    static bool overrides_any(Function f, Class of);
    /* [except.spec]/4: of the complete class `of`, whose members' exception
       specifications are known */
    static Checked exceptions_no_laxer(Context &context, Class of);
    /* [dcl.constexpr]/3: of a function being defined */
    static Checked literal_signature(Context &context, Function defined,
                                     ParameterList parameters);
    /* [class.virtual]/17: once `of` is complete */
    static void overriders_deleted_alike(Context &context, Class of);
    /* [temp.inst]/3: a class template's member enumeration, instantiated */
    Checked instantiated_enumeration(Substitution &substitution,
                                     Enumeration pattern);
    /* ... and its enumerator-list's */
    Checked member_enumeration_definition(EnumSpecifier written);
    Checked instantiated_enumerators(Substitution &substitution,
                                     Enumeration made, Enumeration pattern);
    /* [stmt.pre]/4: the variable a condition declares, in the current
       scope */
    Analysed<Variable> condition_variable(ConditionDeclaration written);
    Analysed<RangeDeclaration>
    range_declaration(cplusplus::ForRangeDeclaration written);
    Analysed<Variable> initialized_variable(const NamedDeclaration &declared,
                                            Expression element);
    explicit DeclarationRules(Context &context) : context(context)
    {
    }
    /* what a class's layout has no rules for refused, before it is laid
       out */
    Checked close_layout(Class defined);
    /* [class.union.anon]/1: the names of the members of the anonymous union
       (`what`: or struct) `c`, declared in the current scope */
    Checked bind_anonymous(Class c, const char *what);
    /* [class.access]: the access of those names, the anonymous union's */
    void names_accessed(Class c, MemberAccess access, bool written);
    /* [class.union]/1: the member `name` of `of` is of no reference type when
       that is a union */
    Checked no_reference_in_union(Class of, Location at, Name name, Type type);
    /* [dcl.pre]/1: a declaration of the translation unit */
    /* [basic.link]/1: the translation unit's declarations, in order */
    void translation_unit(syntax::TranslationUnit written);
    void declaration(syntax::Declaration written);
    void analyse_declaration(syntax::Declaration written);
    /* [dcl.pre]: a simple-declaration */
    Checked simple_declaration(syntax::SimpleDeclaration written);
    /* [dcl.pre]/6: a static_assert-declaration */
    Checked static_assert_declaration(StaticAssertDeclaration written);
    Analysed<Optional<Expression>>
    static_assert_kept(StaticAssertDeclaration written);
    /* [class.conv.fct]/1: the type a conversion-function-id converts to */
    Analysed<Type> conversion_type(ConversionFunctionId written);
    Checked static_assert_holds(StaticAssertDeclaration written,
                                Expression analysed);
    /* [dcl.link]: a linkage-specification */
    void linkage_specification(LinkageSpecification written);
    /* [dcl.typedef]/2: an alias-declaration */
    Checked alias_declaration(syntax::AliasDeclaration written);
    Analysed<Type> alias_type(syntax::AliasDeclaration written);
    /* [temp.alias]/1: an alias template's declaration */
    /* [temp.param]/4: the constraint of the type-constraint `written` on
       the parameter `constrained` */
    Analysed<Expression> type_constraint(TypeConstraint written,
                                         Type constrained);
    /* [temp.constr.decl]/3: into `constraints`, those of the
       type-constraints of `written`'s parameters and its
       requires-clause, and a function template's trailing one */
    Checked parameter_constraint(TypeConstraint written, uint32_t i,
                                 ScratchFrame<TemplateParameter> &parameters,
                                 TemplateConstraints &constraints);
    Checked head_constraints(TemplateParameterList list, RequiresClause clause,
                             ScratchFrame<TemplateParameter> &parameters,
                             TemplateConstraints &constraints);
    Checked head_constraints(syntax::TemplateHead written,
                             ScratchFrame<TemplateParameter> &parameters,
                             TemplateConstraints &constraints)
    {
        return head_constraints(written.template_parameter_list(),
                                written.requires_clause(), parameters,
                                constraints);
    }
    /* (`written`: a requires-clause, or none) */
    Checked trailing_constraint(SyntaxElement written,
                                const DeclaratorMeaning &meaning,
                                TemplateConstraints &constraints);
    /* `meaning` with the requires-clause `written` (or none) of a function
       that is no template: [dcl.decl]/4 */
    Analysed<DeclaratorMeaning> constrained(SyntaxElement written,
                                            DeclaratorMeaning meaning);
    /* [over.dcl]/1: whether the declaration `meaning` has the trailing
       requires-clause of `earlier`, so that it may redeclare it */
    Analysed<bool> same_constraint(Function earlier,
                                   const DeclaratorMeaning &meaning);
    Analysed<Expression> clause_expression(SyntaxElement written);
    Checked conjoin(TemplateConstraints &constraints, Expression constraint);
    /* [temp.concept]/1 */
    void concept_definition(ConceptDefinition written,
                            const ScratchFrame<TemplateParameter> &parameters,
                            const TemplateConstraints &constraints);
    void alias_template(syntax::AliasDeclaration written,
                        const ScratchFrame<TemplateParameter> &parameters,
                        const TemplateConstraints &constraints);
    /* [dcl.enum]/3 */
    Checked opaque_enum_declaration(OpaqueEnumDeclaration written);
    Checked enumerator_list(EnumSpecifier written, Enumeration e);
    /* (`member`: in a member-specification, the access its
       using-declarators get, [class.access]/1, and whether an
       access-specifier wrote it) */
    struct MemberAccessGiven {
        MemberAccess access;
        bool written;
    };
    /* [namespace.udecl]: a using-declaration outside a class */
    Checked using_declaration(UsingDeclaration written);
    Checked using_directive(UsingDirective written);
    Analysed<Enumeration>
    enumeration_of_template_id(ElaboratedEnumSpecifier written);
    Checked enumerators_used(Enumeration named, Location at,
                             Optional<MemberAccessGiven> member);
    Checked namespace_alias_definition(NamespaceAliasDefinition written);
    /* ... in a member-specification */
    Checked member_using_declaration(UsingDeclaration written,
                                     MemberAccessGiven access);
    /* [temp.inst]/3: `member`, a using-declarator of the pattern, of the
       base class `base` of `made`, whose scope is current */
    Checked instantiated_using(Class made, Declaration member, Type qualifier,
                               Optional<Type> converts_to);
    Type converting_qualifier(Type qualifier, Name name, Type to);
    /* [namespace.udecl]/14: a base's function template that `t`, just
       declared in this class, is equivalent to is hidden */
    Checked hide_equivalent_templates(Location at, Template t);
    Checked using_enum_declaration(UsingEnumDeclaration written,
                                   Optional<MemberAccessGiven> member = {});
    Checked named_types(SyntaxElement id, Type returns,
                        ParameterList parameters);
    /* [over.oper]: an operator function's declaration */
    Checked operator_function(Location id, Name name, ParameterList parameters,
                              bool member, bool static_);
    /* ... /7: a parameter of class or enumeration type, or a reference */
    static bool has_class_operand(ParameterList parameters);
    /* [dcl.fct.def.general] */
    /* `head`: of a class template's member outside it, the template-heads
       (`heads`) all its class's ([temp.mem.func]/1) */
    Analysed<Function> function_definition(syntax::FunctionDefinition written,
                                           bool head = false);
    Optional<Failed> misplaced_specifiers(DeclSpecifiers &specifiers,
                                          bool qualified);
    Analysed<Function> function_defined(syntax::FunctionDefinition written,
                                        bool head, QualifiedId qualified_id,
                                        DeclSpecifiers &specifiers,
                                        Type return_type,
                                        DeferredAccessCheck &access);
    /* [namespace.def] */
    void named_namespace_definition(syntax::NamedNamespaceDefinition written);
    void nested_namespace_definition(syntax::NestedNamespaceDefinition written);
    /* [temp.pre] */
    void template_declaration(syntax::TemplateDeclaration written);
    /* [dcl.name]/1: the type a type-id names */
    /* [dcl.struct.bind]/1: a name of the identifier-list, and the bindings
       of `names` to `initial` of the declared type (`cv auto`, or a
       reference to it) */
    struct BoundName {
        Name name;
        Location where;
    };
    Analysed<Type> range_bindings(cplusplus::ForRangeDeclaration written,
                                  ScratchFrame<BoundName> *names);
    Checked bind(Location at, Type declared, Expression initial,
                 const VariableSpecifics &specifics,
                 const ScratchFrame<BoundName> &names);
    /* [dcl.type.auto.deduct]/4: U, the type that replaces the
       placeholder, and T', the variable's type: T with U for it */
    struct Deduction {
        Type replacement, completed;
    };
    Analysed<Deduction> deduced_type(Location at, Optional<Name> variable,
                                     Type declared, Expression initial);
    /* [dcl.spec.auto]/3: a function's return type, deduced */
    Analysed<Type> deduce_return(Function f, Location at,
                                 Optional<Expression> operand);
    Checked finish_return_deduction(Function f);
    Checked return_deduced(Location at, Function f);
    /* [dcl.type.decltype]/1 */
    Type decltype_of(Expression e);
    /* (placeholder: a trailing-return-type may have one) */
    Analysed<Type> type_id(SyntaxElement written, bool placeholder = false);
    /* [temp.arg]: the template-arguments `written` (of
       template_argument_items) for `of`'s parameters, appended to `out`
       (`first`: the count of the first parameters' arguments, already its last) */
    /* (`leading`: the first arguments alone may be written, a function
       template's explicit ones, [temp.arg.explicit]/3) */
    Checked template_arguments(Template of,
                               const ScratchFrame<SyntaxElement> &written,
                               SyntaxElement at,
                               ScratchFrame<TemplateArgument> *out,
                               bool leading = false, uint32_t first = 0);
    /* ... of an explicit specialization or instantiation: [temp.spec]/6:
       "The usual access checking rules do not apply" */
    Checked specialized_arguments(Template of,
                                  const ScratchFrame<SyntaxElement> &written,
                                  SyntaxElement at,
                                  ScratchFrame<TemplateArgument> *out,
                                  bool leading = false);
    /* [temp.dep]: the name `written` as a member of the dependent type
       `qualifier` (the placeholder: of a dependent object), a
       DependentName type */
    Analysed<Type> written_member_name(Type qualifier,
                                       syntax::UnqualifiedName written);
    /* [temp.arg]/1: the arguments `list` of a template-id whose template
       is not known yet (a name of a dependent type or object), each read
       by its written form, kept as one list
       (Specializations::pack) */
    Analysed<SpecializationIndex> dependent_arguments(SyntaxElement list);
    /* [dcl.type.decltype]/1 */
    Analysed<Type> decltype_specifier(DecltypeSpecifier written);
    /* [temp.names]/1: the class a class template's template-id names */
    Analysed<Type> template_id_type(SimpleTemplateId written);
    Analysed<Type> template_id_type(SimpleTemplateId written, Template of);
    /* [dcl.type.simple]: the type one simple-type-specifier names (of
       [expr.type.conv]) */
    Analysed<Type> simple_type_specifier(SyntaxElement written);
    /* [ext:clang_atomic]: _Atomic(`value`), or its error at `written` */
    Analysed<Type> atomic_type(SyntaxElement written, Type value);
    Analysed<FunctionParameters> parameter_clause(SyntaxRef written,
                                                  FunctionParameters list);
    /* [expr.prim.req.type]/1: the type a type-requirement names */
    Analysed<Type> type_requirement(TypeRequirement written);

    Analysed<DeclaratorMeaning>
    declared_function(SyntaxElement whole, SyntaxElement d1,
                      syntax::ParametersAndQualifiers written_parameters,
                      Type specified, FunctionParameters parameters);
    Analysed<DeclaratorMeaning>
    trailing_return_declarator(TrailingReturnDeclarator written, Type specified,
                               bool composed);
    Checked return_placeholder(const DeclSpecifiers &specifiers,
                               const DeclaratorMeaning &meaning);
    Checked placeholder_of_virtual(const DeclSpecifiers &specifiers,
                                   const DeclaratorMeaning &meaning);

    /* [except.pre]/1: what an exception-declaration declares: its type as
       written, and its name ({}: none) */
    struct ExceptionDeclared {
        Type type;
        SyntaxElement id;
    };
    Analysed<ExceptionDeclared>
    exception_declaration(syntax::ExceptionDeclaration written);

    /* [expr.new]/1: the type of a new-type-id, or of its elements when
       `bound` is the first `[ ]` of its noptr-new-declarator */
    struct NewType {
        Type type;
        /* [dcl.spec.auto]/2: a placeholder in it, as written */
        SyntaxElement placeholder;
        bool array = false;
        SyntaxElement bracket, bound;
    };
    Analysed<NewType> new_type_id(NewTypeId written);
    /* ... or of the type-id in its parentheses */
    Analysed<NewType> new_parenthesized_type(SyntaxElement type_id);
    /* [dcl.type.auto.deduct]/2.2: `declared`, of a placeholder, deduced
       from the new-initializer's one expression */
    Analysed<Type> new_deduced_type(SyntaxElement at, Type declared,
                                    Expression initial);

    /* [dcl.spec.auto]/2: a function parameter's placeholder */
    struct PlaceholderParameter {
        SyntaxElement placeholder;
        bool pack = false;
    };
    /* [expr.prim.lambda.closure]/3 (rules/expression/lambda-expression.cpp):
       a generic lambda's template parameters, and a lambda-declarator's
       parameter-declaration-clause and noexcept-specifier */
    Checked
    lambda_template_parameters(TemplateParameterList written,
                               const ScratchFrame<PlaceholderParameter> &auto_,
                               ScratchFrame<TemplateParameter> *parameters);
    /* [dcl.fct]/18 (abbreviated-template.cpp): the parameters a
       parameter-declaration-clause's placeholders invent */
    void placeholder_parameters(SyntaxRef clause,
                                ScratchFrame<PlaceholderParameter> *found);
    Checked
    invented_parameters(const ScratchFrame<PlaceholderParameter> &placeholders,
                        ScratchFrame<TemplateParameter> *parameters);
    Checked
    invented_constraints(const ScratchFrame<PlaceholderParameter> &placeholders,
                         ScratchFrame<TemplateParameter> &parameters,
                         TemplateConstraints &constraints);
    Analysed<SyntaxElement> abbreviated_clause(SyntaxElement declaration);
    /* [dcl.fct]/18: the function or member function template that a
       declaration without a template-head of its own is when its
       parameter-declaration-clause has a placeholder (then analysed or
       reported here), and a member's body */
    struct AbbreviatedTemplate {
        bool declared = false;
        Optional<MemberFunctionBody> body;
    };
    AbbreviatedTemplate abbreviated_template(SyntaxElement declaration);
    Optional<MemberFunctionBody> abbreviated_template(
        SyntaxElement declaration,
        const ScratchFrame<PlaceholderParameter> &placeholders);
    /* [temp.mem]/1: whether the template-heads written, the last with
       `parameters`, are all of the classes that `declaration`'s
       declarator-id is a member of */
    Analysed<bool>
    heads_of_classes(SyntaxElement declaration,
                     const ScratchFrame<TemplateParameter> &parameters);
    /* the access a member declared here has ([temp.deduct.guide]/3) */
    Optional<MemberAccess> guide_access;
    bool all_deducible(Function guide,
                       const ScratchFrame<TemplateParameter> &parameters,
                       SyntaxElement at);
    void deduction_guide(DeductionGuide written,
                         const ScratchFrame<TemplateParameter> &parameters,
                         const TemplateConstraints &constraints);
    void
    templated_declaration(SyntaxElement declaration,
                          const ScratchFrame<TemplateParameter> &parameters,
                          const TemplateConstraints &constraints);
    Optional<MemberFunctionBody>
    templated_member(SyntaxElement declaration,
                     const ScratchFrame<TemplateParameter> &parameters,
                     const TemplateConstraints &constraints);
    Analysed<FunctionParameters> lambda_parameters(LambdaDeclarator written,
                                                   FunctionParameters list);

  private:
    friend class LambdaRules; /* a lambda-declarator's parts */
    Checked only_type_specifiers(const DeclSpecifiers &specifiers,
                                 const char *what);
    /* [dcl.spec]: the type the decl-specifier-seq specifies */
    /* (specifiers: where typedef, constexpr or consteval may appear, set
       from them) */
    /* (also a defining-type-specifier-seq or type-specifier-seq: the
       parse keeps from them what they cannot hold) */
    Analysed<Type>
    decl_specifier_seq(SyntaxRef written, bool declarators = true,
                       Optional<DeclSpecifiers &> specifiers = none_value,
                       Optional<uint32_t &> alias_alignment = none_value);
    /* `alias_alignment`: where the declaration may have a typedef-name of
       another alignment than its type's, that (aliased_type) */
    Analysed<Type> specified_type(SyntaxRef written, bool declarators,
                                  Optional<DeclSpecifiers &> specifiers,
                                  AttributeEffects::VectorSize &vector,
                                  SyntaxElement &atomic,
                                  Optional<uint32_t &> alias_alignment);
    /* [ext:clang_atomic] (atomic-type.cpp) */
    Analysed<Type> atomic_specifier(ClangAtomicTypeSpecifier written);
    Analysed<Type> atomic_qualified(SyntaxElement written, Type type);
    /* [dcl.type.class.deduct]/1: where the template-name of a class template
       is a placeholder for a class deduced */
    bool deduces_class = false;
    Analysed<Type> template_as_type(SyntaxElement identifier, Template of);
    /* [dcl.type.class.deduct]/2: "The placeholder is replaced by the return
       type of the function selected"; no type is made of it (clang's words
       for `what`) */
    Checked no_deduced_class(SyntaxElement at, Type specified,
                             const char *what);
    /* [expr.type.conv]/1: the type `written` names, or the placeholder for
       one */
  public:
    Analysed<Type> converted_type(SyntaxElement written);

  private:
    /* [dcl.decl], [dcl.meaning] */
    /* `composed`: `specified` is no longer the decl-specifier-seq's type
       but one an enclosing declarator made of it ([dcl.ref]/6 collapses
       only a reference a typedef-name denotes) */
    Analysed<DeclaratorMeaning>
    declarator(SyntaxElement written, Type specified, bool composed = false);
    Failed pack_not_allowed(SyntaxElement at);
    Analysed<DeclaratorMeaning> parameter_declarator(SyntaxElement written,
                                                     Type specified);
    Analysed<Type> ptr_operator(syntax::PtrOperator written, Type operand,
                                bool composed);
    Analysed<Type> member_pointer(syntax::PtrOperator written,
                                  NestedNameSpecifier of_class, Type member);
    /* [dcl.array]: a noptr-declarator's `[ ]` suffixes, from `first` */
    Checked
    declarator_suffixes(ScratchFrame<syntax::DeclaratorSuffix> &suffixes,
                        SyntaxElement &entity,
                        Optional<AttributeEffects &> effects = none_value);
    Analysed<Type>
    array_suffixes(const ScratchFrame<syntax::DeclaratorSuffix> &suffixes,
                   SyntaxElement declared, Type element);
    /* [dcl.name]: the type an abstract-declarator makes of `specified` */
    Analysed<Type> abstract_declarator(SyntaxElement written, Type specified,
                                       bool composed = false);
    /* `declared`: the declarator-id the array suffix is of ({} in an
       abstract declarator) */
    Analysed<Type> variable_length_array(SyntaxElement bound,
                                         Expression prvalue, Type element,
                                         SyntaxElement declared);
    Checked array_element(SyntaxElement bracket, Type element);
    Analysed<Type> array_suffix(SyntaxElement bracket, SyntaxElement bound,
                                Type element, SyntaxElement declared);
    /* [dcl.fct]/6: whether a declaration, pointer or reference may be of
       `type`, a function type */
    Checked unqualified_function(SyntaxElement at, Type type, const char *what);
    /* [dcl.fct]/4: parameters-and-qualifiers */
    Analysed<FunctionParameters> parameters_and_qualifiers(
        syntax::ParametersAndQualifiers written, bool declares,
        Optional<AttributeEffects &> effects = none_value);
    /* [except.spec]/2: the exception specification of `list`, whose scope
       and implicit object's qualifiers are known; `declares`: of a
       function being declared */
    Checked noexcept_specifier(SyntaxElement written, FunctionParameters &list,
                               bool declares);
    Analysed<ExceptionSpecification>
    exception_specification(SyntaxElement argument);
    /* [class.mem]/6: of the members of a class now complete */
    void deferred_exceptions(const OwnedArray<DeferredException> &deferred);
    void overriders_no_laxer(Class of);
    /* whether d1 of `d1 ( parameter-declaration-clause )` is the
       declarator-id, so that a function is declared */
    bool declares_function(SyntaxElement d1);
    /* [expr.prim.this]/2: the type of `*this` in a declarator of
       parameters `list` */
    Optional<Type> declarator_object(const FunctionParameters &list);
    /* "function of (parameters) returning T", whose exception specification
       must be known */
    Analysed<Type> function_type(SyntaxElement at, Type returns,
                                 FunctionParameters parameters);
    Failed exception_specification_mismatch(SyntaxElement id, Function earlier);
    static SyntaxElement defined_type(syntax::DeclSpecifierSeq written);
    /* (`adjoining`: an ellipsis follows without a comma; whether it
       declares a pack) */
    Analysed<bool> parameter_declaration(syntax::ParameterDeclaration written,
                                         FunctionParameters &list,
                                         ScratchFrame<Name> &names,
                                         bool adjoining);
    /* [dcl.fct]/18: the placeholders of the function template whose
       declarator is analysed, and its template parameters, until its
       trailing_constraint adds their type-constraints */
    struct AbbreviatedHead {
        const ScratchFrame<PlaceholderParameter> &placeholders;
        ScratchFrame<TemplateParameter> &parameters;
    };
    Optional<const AbbreviatedHead &> abbreviated_head;
    /* [dcl.spec.auto]/2: the invented template parameter the next parameter
       with auto declares (none: auto is refused) */
    Optional<TemplateParameterPosition> invented;
    /* [dcl.fct]/8, [basic.link]/11: a redeclaration's is the earlier's */
    Checked same_exception_specification(SyntaxElement id, Function earlier,
                                         ParameterList later);
    /* [dcl.fct.def.general]/2: a definition's parameters are complete */
    Checked parameters_complete(Function function);
    /* [dcl.decl]/3: one init-declarator of a declaration whose
       decl-specifiers specify `type` */
    Checked init_declarator(Type type, SyntaxElement written,
                            const DeclSpecifiers &specifiers,
                            SyntaxElement requires_clause = {});
    /* [dcl.typedef]: the typedef-name a declarator of a typedef
       declaration declares */
    Checked typedef_name(SyntaxElement written, Type type,
                         const DeclSpecifiers &specifiers);
    /* [ext:gnu_attributes]: what the attributes of a variable's
       declaration ask, given to it */
    Checked variable_effects(Variable variable,
                             const AttributeEffects &effects);
    /* [dcl.typedef]/1, /2: `id` declared as a typedef-name of `type` */
    Checked declare_typedef_name(SyntaxElement id, Type type,
                                 uint32_t alignment = 0);
    /* a message's string-literal, its text without its quotes appended to
       `message`; false for one with a prefix or an escape */
    static bool message_text(Context &context, SyntaxElement literal,
                             common::Buffer *message);
    [[gnu::cold, gnu::noinline]] Failed
    static_assert_failed(StaticAssertDeclaration written, Expression condition);
    [[gnu::cold, gnu::noinline]] Failed incomplete_variable(SyntaxElement id,
                                                            Type type);
    Type earlier_bound(SyntaxElement id, Type type);
    Checked constinit_redeclared(SyntaxElement constinit_, SyntaxElement id,
                                 Variable earlier, bool defines);
    /* [dcl.attr.noreturn]/1: the noreturn attribute of a declaration of
       `function`, among `leading` and its declarator's, is its first
       declaration's too */
    Checked constructor_specifiers(const DeclSpecifiers &specifiers,
                                   const DeclaratorMeaning &meaning);
    Checked noreturn_declared(const DeclaratorMeaning &meaning,
                              SyntaxElement leading, Function function,
                              bool first);
    DeclaratorMeaning through_function_type(const DeclaratorMeaning &meaning);
    /* [dcl.constinit]/1: a function is not declared constinit */
    Checked not_constinit(const DeclSpecifiers &specifiers);
    /* `specifier`, a thread_local, __thread or _Thread_local, as written */
    const char *thread_word(SyntaxElement specifier) const;
    Checked thread_specifier(SyntaxElement specifier,
                             Optional<DeclSpecifiers &> specifiers);
    /* [dcl.stc]/1: nor thread_local, nor a non-static data member */
    Checked not_thread_local(const DeclSpecifiers &specifiers);
    Checked function_declarator(const DeclaratorMeaning &meaning,
                                const syntax::InitDeclaratorParts &parts,
                                const DeclSpecifiers &specifiers);

    /* [dcl.fct]: the function a function declarator declares, new or
       redeclared */
    Analysed<Function> function_declaration(const DeclaratorMeaning &meaning,
                                            Type returns,
                                            const DeclSpecifiers &specifiers);
    Analysed<Function> function_entity(const DeclaratorMeaning &meaning,
                                       Type returns,
                                       const DeclSpecifiers &specifiers);
    /* [dcl.pre]/11: the variable an object declaration defines */
    /* [dcl.constexpr]/1, /10: a variable may be constexpr, then
       initialized, never consteval */
    Checked constexpr_variable(SyntaxElement id, Type type,
                               ConstexprSpecifier constexpr_, bool initialized);
    Analysed<Variable> destroyed(SyntaxElement id, Variable defined);
    /* [dcl.type.class.deduct]/1: "deduced from the initializer" */
    struct DeducedClass {
        Type replacement;
        Optional<Expression> initial;
    };
    Analysed<DeducedClass>
    deduced_class_variable(SyntaxElement id, Type declared,
                           const DeclSpecifiers &specifiers,
                           SyntaxElement initializer);
    Analysed<Variable> variable_definition(SyntaxElement id, Type type,
                                           const DeclSpecifiers &specifiers,
                                           SyntaxElement initializer);
    bool initialized_in_class(SyntaxElement id);
    Checked in_class_initializer(SyntaxElement id, Type type,
                                 ConstexprSpecifier constexpr_,
                                 SyntaxElement initializer);
    Analysed<Expression> initial_value(InitializationRules &initialization,
                                       Type type, Optional<Expression> analysed,
                                       SyntaxElement initializer);
    /* [ext:gnu_typeof] */
    Analysed<Type> typeof_specifier(SyntaxElement written);
    /* [dcl.type.auto.deduct]/2.2: E, a deduced variable's initializer */
    Analysed<Expression> placeholder_initializer(SyntaxElement id,
                                                 SyntaxElement placeholder,
                                                 SyntaxElement initializer);
    /* [dcl.struct.bind] (structured-binding.cpp) */
    Checked structured_binding(syntax::SimpleDeclaration written);
    template <class Written>
    Analysed<Type> bound_names(Written written, Type type, bool constrained,
                               ScratchFrame<BoundName> *names);
    Variable unnamed_variable(Location at, Type type,
                              const VariableSpecifics &specifics);
    Analysed<Variable> array_binding_object(Location at, Type declared,
                                            Expression initial,
                                            const VariableSpecifics &specifics);
    Analysed<Expression> element_of(Expression array, uint32_t i);
    void declare_binding(BoundName name, Type type, Expression lvalue,
                         const VariableSpecifics &specifics);
    Checked as_many_names(Location at, Type type, uint64_t count,
                          uint32_t names);
    Checked bind_elements(Variable e, const VariableSpecifics &specifics,
                          const ScratchFrame<BoundName> &names);
    static Optional<Class> class_of_members(Class c, Optional<Class> &other);
    Checked bind_members(Variable e, Class c,
                         const VariableSpecifics &specifics,
                         const ScratchFrame<BoundName> &names);
    Checked bind_tuple_element(Variable e, Type type,
                               const VariableSpecifics &specifics,
                               BoundName name, uint32_t i);
    Checked bind_tuple(Variable e, Type type,
                       const VariableSpecifics &specifics,
                       const ScratchFrame<BoundName> &names);
    Optional<Template> std_class_template(const char *name);
    Analysed<Optional<Declaration>>
    trait_member(Location at, const char *trait, const char *name,
                 CheckedSpan<const TemplateArgument> arguments);
    Analysed<Optional<uint64_t>> tuple_size(Location at, Type type);
    Analysed<Expression> tuple_get(Expression e, uint32_t i);
    Analysed<Type> deduced_list_type(Location at, Expression list);
    [[gnu::cold]] Failed not_deduced(Location at, Optional<Name> variable,
                                     Type declared, Expression initial);
    Checked constraint_of_placeholder(SyntaxElement written, Type deduced);
    Analysed<Deduction> deduced_type(SyntaxElement id, Type declared,
                                     Expression initial)
    {
        return deduced_type(context.location(id), context.name(id), declared,
                            initial);
    }
    /* [dcl.stc]: a redeclaration of a variable */
    Analysed<Variable> variable_redeclaration(SyntaxElement id,
                                              Variable earlier, Type type,
                                              bool static_, bool defines,
                                              bool constexpr_);
    /* [dcl.stc]/5, /8: a member's (false: refused or ill-formed) */
    Checked member_storage(StorageClassSpecifier storage, bool function);
    /* [dcl.stc]/1 */
    Checked storage_class_specifier(SyntaxElement specifier,
                                    Optional<DeclSpecifiers &> specifiers);
    /* [dcl.fct.def.delete]/1: `function` defined as deleted */
    Analysed<Function> deleted_definition(syntax::FunctionBody written,
                                          Function function, bool redeclared);
    /* [dcl.fct.def.default]/1: `function`, a member of `of`, defaulted in
       its class */
    Analysed<Function> defaulted_comparison(Function function);
    /* [dcl.fct.def.default]/1: the error for what may not be defaulted */
    [[gnu::cold, gnu::noinline]] Failed
    not_defaulted(syntax::FunctionBody written, bool comparison = false);
    /* ... `function`, explicitly defaulted, has a special member function's
       type */
    Checked special_member(syntax::FunctionBody written, Function function,
                           Class of);
    Analysed<Function> defaulted_definition(syntax::FunctionBody written,
                                            Function function, Class of);
    /* [dcl.fct.def.general]/1: function-body */
    /* (defined: the function the body defines; none for a template's) */
    Analysed<Statement> function_body(syntax::FunctionBody written,
                                      Type return_type,
                                      FunctionParameters parameters,
                                      Optional<Function> defined);
    /* [dcl.constexpr]/6: the function whose body was just analysed
       (`complete`: without an error) returns something */
    Checked constexpr_result(Function f, bool complete);
    /* [basic.scope.block]/2: an error when the name redeclares a
       parameter in the function's outermost block */
    Checked parameter_not_redeclared(SyntaxElement id);
    Checked controlling_not_redeclared(SyntaxElement id);

  public:
    /* [temp.inst]/3: a class template's member enumeration `pattern`,
       declared in the current scope of a specialization */

  private:
    /* [namespace.udir], [namespace.alias], [namespace.unnamed]
       (using-directive.cpp) */
    Analysed<Namespace> namespace_name(NestedNameSpecifier qualifier,
                                       SyntaxElement identifier);
    void unnamed_namespace_definition(UnnamedNamespaceDefinition written);
    /* [basic.link]/6: the member of the innermost enclosing namespace a
       block-scope declaration names (block-declaration.cpp) */
    /* [namespace.memdef]/3: the function of `name` and `parameters` that
       `target` has, a friend's not yet declared there too
       (block-declaration.cpp) */
    Optional<Function> earlier_function(Scope target, Name name,
                                        ParameterList parameters);
    /* [over.load]/2.1, [dcl.constexpr]/1, [except.spec]: a friend or
       block-scope declaration of `earlier` agrees with it */
    Checked redeclares(SyntaxElement id, Function earlier, Type returns,
                       ParameterList parameters, ConstexprKind constexpr_);
    Analysed<Function> block_function(const DeclaratorMeaning &meaning,
                                      Type returns,
                                      const DeclSpecifiers &specifiers);
    Analysed<Variable> block_variable(SyntaxElement id, Type type);
    Checked block_name(SyntaxElement id, Declaration entity);
    /* [namespace.def]/2, /5: the namespace a definition of this name
       extends, or a new one */
    Analysed<Namespace> namespace_named(SyntaxElement identifier, bool inline_);
    /* [namespace.def]/2: a namespace of this name introduced in the
       current namespace or in a member of its inline namespace set */
    Optional<Namespace> previous_namespace(Scope region, Name name);
    void nested_namespace(const ScratchFrame<syntax::NestedNamespace> &path,
                          uint32_t i, Optional<syntax::DeclarationSeq> body);
    /* [namespace.def]/3: the declarations of a namespace-body */
    void namespace_body(Namespace entered,
                        Optional<syntax::DeclarationSeq> declarations);

    /* [class.pre]: the class a class-specifier defines, or an
       elaborated-type-specifier names or declares (alone: the whole
       declaration, no declarator) */
    Function function_pattern(Template declared,
                              const DeclaratorMeaning &meaning,
                              ConstexprKind constexpr_kind, bool definition);
    Analysed<Class> class_specifier(syntax::ClassSpecifier written,
                                    Optional<Template> pattern_of = {});
    /* [class.nest]/3: `class X::Y { ... }` */
    Analysed<Class> member_class_definition(syntax::ClassSpecifier written,
                                            ClassKey key,
                                            const AttributeEffects &effects);
    [[nodiscard]] Checked explicit_specifier(ExplicitSpecifier written,
                                             DeclSpecifiers &specifiers);
    void declared_explicit(Function declared, const DeclSpecifiers &specifiers);
    [[nodiscard]] Checked class_attributes(syntax::ClassSpecifier written,
                                           AttributeEffects &effects,
                                           Optional<Template> pattern_of);
    Checked template_attributes(SyntaxElement at, Template of, bool definition,
                                AttributeEffects &effects);
    Checked may_specialize(SyntaxElement at, Template of);
    Analysed<Type> elaborated_class(syntax::ElaboratedClassSpecifier written,
                                    bool declaration_alone);
    Analysed<Optional<Type>>
    elaborated_class_found(syntax::ElaboratedClassSpecifier written,
                           ClassKey key);
    /* [dcl.enum]: the enumeration an enum-specifier defines, an
       opaque-enum-declaration declares or an elaborated-enum-specifier
       names */
    Analysed<Type> enum_specifier(EnumSpecifier written);
    Analysed<Type> elaborated_enumeration(ElaboratedEnumSpecifier written);
    Analysed<Enumeration> enumeration_named(ElaboratedEnumSpecifier written,
                                            bool using_enum);
    Analysed<Enumeration> enumeration_head(const syntax::EnumHeadParts &head,
                                           bool defining);
    Analysed<FundamentalType> enum_base(SyntaxElement base, bool scoped,
                                        Optional<Type> &dependent);
    Analysed<FundamentalType> underlying_of(Type named, Location at);
    Analysed<Type> qualified_type_name(SimpleTypeName written);
    Analysed<Type> typename_specifier(TypenameSpecifier written);
    Analysed<Type> type_named_in(NestedNameSpecifier qualifier,
                                 SyntaxElement identifier,
                                 SimpleTemplateId template_id, bool typename_);
    /* [dcl.type.simple]: the class a type-name names */
    Analysed<Type> type_name(SyntaxElement identifier,
                             Optional<uint32_t &> alignment = none_value);
    /* the type of a typedef-name; one whose alignment is not its type's
       only where `alignment` takes it ([ext:gnu_attributes] aligned) */
    Analysed<Type> aliased_type(SyntaxElement identifier, Declaration alias,
                                Optional<uint32_t &> alignment);
    /* [class.pre]: the class a declaration of this name declares, new or
       redeclared */
    Analysed<Class> class_named(SyntaxElement key_at, SyntaxElement id,
                                ClassKey key, bool definition);
    /* [class.mem] */
    void member_specification(syntax::MemberSpecification written,
                              ScratchFrame<MemberFunctionBody> *bodies);
    /* [temp.mem]/1: a member template of the class being defined */
    /* (its pattern's body, for the class's caller to analyse once the
       class is complete) */
    Optional<MemberFunctionBody>
    member_template(syntax::TemplateDeclaration written);
    void add_visibility(Declaration declared, const AttributeEffects &effects);
    Checked explicit_instantiation(ExplicitInstantiation written);
    Analysed<Class> class_body(syntax::ClassSpecifier written, Class defined);
    /* (in a class, a function's definition waits for the class to be
       complete: `body`) */
    Checked explicit_specialization(ExplicitSpecialization written,
                                    Optional<MemberFunctionBody> &body);
    Checked explicit_class_specialization(
        SyntaxElement class_keyword, Optional<syntax::ClassSpecifier> written,
        NestedNameSpecifier qualifier, SimpleTemplateId id);
    Checked explicit_member_class_specialization(
        SyntaxElement class_keyword, Optional<syntax::ClassSpecifier> written,
        NestedNameSpecifier qualifier, SyntaxElement id);
    Analysed<LookupResult> class_specialized(NestedNameSpecifier qualifier,
                                             Name name, SyntaxElement at);
    Checked
    explicit_function_specialization(FunctionDefinition written,
                                     Optional<MemberFunctionBody> &deferred);
    Checked template_headers(Scope member_of, bool templated, SyntaxElement at);
    Checked explicit_type_specialization(syntax::DeclSpecifierSeq specifiers,
                                         SyntaxElement at);
    Checked
    explicit_enumeration_specialization(const syntax::EnumHeadParts &head,
                                        Optional<EnumSpecifier> written);
    Checked explicit_specialization_declaration(SimpleDeclaration written);
    /* the parts of an explicit specialization's one declarator */
    struct SpecializationDeclarator {
        SyntaxElement declarator, initializer, gnu;
    };
    Checked explicit_member_specialization_declaration(
        syntax::MemberSimpleDeclaration written,
        const ScratchFrame<SyntaxElement> &declarators);
    Checked
    specialization_declarator(syntax::DeclSpecifierSeq written_specifiers,
                              AttributeSpecifierSeq attributes,
                              const SpecializationDeclarator &parts,
                              SyntaxElement written);
    Analysed<Scope> specialized_in(SyntaxElement declarator);
    Analysed<Function> specialized_function(const DeclaratorMeaning &meaning,
                                            const DeclSpecifiers &specifiers);
    Checked specialized_static_member(const DeclaratorMeaning &meaning,
                                      const DeclSpecifiers &specifiers,
                                      SyntaxElement initializer);
    Checked explicitly_instantiated_member(Variable v, bool definition);
    Failed using_conflict(SyntaxElement id, LookupEntry using_);
    Checked using_declarator(UsingDeclarator written, bool typename_);
    Checked member_using_declarator(UsingDeclarator written,
                                    MemberAccessGiven access, bool pack);
    /* the members `name` of `base`, a base class of the class whose scope is
       current, introduced in it */
    Checked introduce_members(Location at, Class base, Name name,
                              bool typename_, MemberAccessGiven access,
                              Optional<Type> conversion = none_value);
    /* (none: it was there already) */
    Analysed<Optional<Declaration>> introduce(Location id, Declaration target);
    Analysed<Type> base_class_type(const syntax::BaseSpecifierParts &parts);
    Checked partial_class_specialization(
        syntax::ClassSpecifier written, SimpleTemplateId id,
        const ScratchFrame<TemplateParameter> &parameters,
        const TemplateConstraints &constraints);
    Analysed<Template> specialized_template(SimpleTemplateId id,
                                            DeclarationKind kind);
    Analysed<Template>
    partial_specialization(Template of, SimpleTemplateId id,
                           const ScratchFrame<TemplateParameter> &parameters,
                           const TemplateConstraints &constraints);
    Checked const_initialized(SyntaxElement id, Type type,
                              ConstexprKind constexpr_kind);
    Checked may_instantiate(SyntaxElement at, Declaration named,
                            Explicitly before, bool qualified, bool definition);
    /* variable-template.cpp: [temp.pre]/3 a variable template or static
       data member template, a partial specialization of one ([temp.class.
       spec]), an explicit specialization ([temp.expl.spec]) and an
       explicit instantiation ([temp.explicit]) */
    Checked variable_template(const DeclaratorMeaning &meaning,
                              const DeclSpecifiers &specifiers,
                              SyntaxElement initializer,
                              const ScratchFrame<TemplateParameter> &parameters,
                              const TemplateConstraints &constraints);
    Checked template_variable_type(const DeclaratorMeaning &meaning,
                                   const DeclSpecifiers &specifiers,
                                   bool initialized, bool defines, Type &type);
    Checked explicit_variable_specialization(const DeclaratorMeaning &meaning,
                                             const DeclSpecifiers &specifiers,
                                             SyntaxElement initializer);
    Checked explicit_variable(Template of,
                              CheckedSpan<const TemplateArgument> arguments,
                              const DeclaratorMeaning &meaning,
                              const DeclSpecifiers &specifiers,
                              SyntaxElement initializer);
    Checked explicitly_instantiated_variable(const DeclaratorMeaning &meaning,
                                             bool definition);
    Checked specialized_in_scope(Template of, SyntaxElement name);
    Checked explicitly_instantiated_of(Declaration member, SyntaxElement at,
                                       bool definition);
    Checked explicitly_instantiated_class(Class c, SyntaxElement at,
                                          bool definition);
    Checked explicitly_instantiated_function(SimpleDeclaration written,
                                             Type returns,
                                             const DeclSpecifiers &specifiers,
                                             bool definition);
    /* [temp.expl.spec], [temp.explicit]/4: the function template
       specialization a declaration of `meaning` names (its declarator-id a
       template-name or template-id), its arguments deduced from the
       declared type ([temp.deduct.decl]); made with `own`'s properties
       when new, and only of a template whose namespace `here` is (when
       given: the templates elsewhere are not matched, nothing is made of
       them).  `matches` counts the templates it matches: the caller
       judges none or several */
    struct NamedSpecialization {
        SyntaxElement id;
        Name name;
        Optional<Function> chosen;
        uint32_t matches = 0;
    };
    Analysed<NamedSpecialization> named_specialization(
        const DeclaratorMeaning &meaning, Optional<SpecializationDeclared> own,
        Optional<Scope> here,
        Optional<CheckedSpan<const TemplateArgument>> made = {});
    static bool in_namespace_of(Scope here, Declaration d);
    bool specializes_member_template() const;
    bool respecializes(Template earlier) const;
    Checked specialized_member(const DeclaratorMeaning &meaning,
                               CheckedSpan<const Declaration> found,
                               NamedSpecialization &named);
    Checked signature_encodable(Type type, SyntaxElement at);
    Optional<MemberFunctionBody>
    member_function_template(syntax::FunctionDefinition d,
                             const ScratchFrame<TemplateParameter> &parameters,
                             const TemplateConstraints &constraints);
    void member_template_declaration(
        syntax::MemberSimpleDeclaration d, SyntaxElement one,
        const ScratchFrame<TemplateParameter> &parameters,
        const TemplateConstraints &constraints);
    Optional<MemberFunctionBody> member_function_template_declared(
        SyntaxElement leading, syntax::DeclSpecifierSeq specifiers,
        SyntaxElement declarator,
        const ScratchFrame<TemplateParameter> &parameters,
        TemplateConstraints constraints, SyntaxElement requires_clause,
        bool definition, SyntaxElement initializer = SyntaxElement());
    void member_function_definition(syntax::FunctionDefinition written,
                                    ScratchFrame<MemberFunctionBody> *bodies);
    Checked
    static_overload_allowed(const DeclaratorMeaning &meaning,
                            const ScratchFrame<TemplateParameter> &parameters,
                            bool is_static);
    Checked function_template_alone(const DeclaratorMeaning &meaning,
                                    const TemplateConstraints &constraints);
    void constructor_declaration(syntax::MemberSimpleDeclaration written);
    Analysed<Function> member_function(const DeclaratorMeaning &meaning,
                                       Type returns,
                                       ConstexprSpecifier constexpr_,
                                       bool static_,
                                       VirtualSpecifiers virtuals = {});
    Checked template_overloads_by_object(
        SyntaxElement id, Template earlier, const DeclaratorMeaning &meaning,
        const ScratchFrame<TemplateParameter> &parameters);
    Checked overloads_by_object(SyntaxElement id, Function earlier,
                                ParameterList parameters, bool static_);
    /* [class.virtual]: whether the member function `f` is virtual, the
       one it overrides, and their rules */
    Checked virtual_function(SyntaxElement id, Function f, Class of,
                             VirtualSpecifiers virtuals);
    /* ... of a function that overrides those of the bases of `of`: what
       it must be to override each */
    static Checked overrides(Context &context, Function f, Class of,
                             bool deleted);
    /* [class.mem]/1: a virt-specifier-seq's override and final */
    void virt_specifiers(SyntaxElement seq, VirtualSpecifiers &out);
    void member_declaration(syntax::MemberSimpleDeclaration written);
    /* [class.friend] (friends.cpp) */
    void friend_declaration(syntax::MemberSimpleDeclaration written, Type type,
                            const DeclSpecifiers &flags,
                            const ScratchFrame<SyntaxElement> &declarators);
    Analysed<Function> friend_function(const DeclaratorMeaning &meaning,
                                       Class befriending,
                                       const DeclSpecifiers &flags);
    Analysed<Type> friend_class(syntax::ElaboratedClassSpecifier written);
    Checked
    friend_template_defaults(const ScratchFrame<TemplateParameter> &parameters,
                             bool definition);
    /* [temp.friend]: `template<...> friend class X;`, X a class template
       declared before */
    void
    friend_class_template(syntax::DeclSpecifierSeq specifiers,
                          const ScratchFrame<TemplateParameter> &parameters,
                          const TemplateConstraints &constraints);
    void qualified_friend_class_template(
        Class befriending, syntax::ElaboratedClassSpecifier written,
        const ScratchFrame<TemplateParameter> &parameters,
        const TemplateConstraints &constraints);
    void
    befriend_class_template(Class befriending, Template found, SyntaxElement id,
                            const ScratchFrame<TemplateParameter> &parameters,
                            const TemplateConstraints &constraints);
    Optional<MemberFunctionBody>
    friend_function_template(const DeclaratorMeaning &meaning,
                             Optional<Scope> region,
                             const ScratchFrame<TemplateParameter> &parameters,
                             const TemplateConstraints &constraints,
                             const DeclSpecifiers &specifiers, bool definition);
    void
    qualified_friend_template(const DeclaratorMeaning &meaning, Scope region,
                              const ScratchFrame<TemplateParameter> &parameters,
                              const TemplateConstraints &constraints,
                              bool definition, bool of_template);

  public:
    Checked direct_base(Class derived, Class base, Location at);
    /* [temp.inst]/3 (friends.cpp) */
    Checked instantiated_friend(Substitution &substitution, Class made,
                                Declaration member);

  private:
    /* [class.dtor]/15: the destructors a destructor of `c` invokes are
       accessible */
    Checked subobject_destructors(Class c);
    Checked base_clause(Class derived, BaseClause written);
    Checked base_specifier(Class derived,
                           const syntax::BaseSpecifierParts &parts,
                           OwnedArray<DependentBaseRecord> &dependent,
                           uint32_t &written_before);
    Analysed<Type> base_class(const syntax::BaseSpecifierParts &parts);
    Checked bit_field(const syntax::MemberDeclaratorParts &parts, Type type,
                      const DeclSpecifiers &flags,
                      const SymbolAttributes &asked);
    Analysed<Expression>
    bit_field_width(const syntax::MemberDeclaratorParts &parts);

  public:
    Analysed<Optional<int64_t>> width_value(Location at, Expression prvalue);

  private:
    Checked not_virtual_member(const DeclSpecifiers &flags);
    Checked unnamed_bit_field(const syntax::MemberDeclaratorParts &parts,
                              Type type, const DeclSpecifiers &flags,
                              const SymbolAttributes &asked);

  public:
    Checked check_bit_field(Location at, Name name, Type type,
                            Optional<int64_t> width);

  private:
    Checked bit_field_effects(const AttributeEffects &effects);
    /* [class.union.anon] (rules/class/anonymous-unions.cpp): the unnamed
       object of `type`, the class of the class-specifier
       `specifiers.anonymous`: a member of the class being defined, or a
       variable of the namespace or block */
    Checked anonymous_object(Type type, const DeclSpecifiers &specifiers);
    Checked anonymous_member(Declaration member, const char *what);
    Checked anonymous_variable(Class c, Type type,
                               const DeclSpecifiers &specifiers);
    /* [class.union.anon]/4: at most one variant member of the union `defined` has
       a default member initializer */
    Checked one_variant_initializer(
        Class defined, const OwnedArray<DeferredInitializer> &initializers);
    Checked default_member_initializer(const DeferredInitializer &deferred);
    void constexpr_defaulted(Class of);
    void member_declarator(SyntaxElement member, SyntaxElement requires_clause,
                           Type type, const DeclSpecifiers &flags);
    Analysed<DataMember> data_member(SyntaxElement id, Type type,
                                     bool mutable_);
    /* [temp.param] */
    /* [temp.arg]: one template-argument, for `of`'s parameter `i` */
    Checked template_argument(Optional<Template> of, uint32_t i,
                              SyntaxElement argument, bool unknown,
                              ScratchFrame<TemplateArgument> &out);
    Analysed<TemplateParameterKind> written_form(SyntaxElement argument);
    /* [temp.arg.template]/1: the template a template-argument names */
    Analysed<TemplateArgument>
    template_template_argument(SyntaxElement written);
    Checked
    template_template_parameter(syntax::TypeParameter written,
                                TemplateParameter parameter,
                                ScratchFrame<TemplateParameter> *parameters);
    Checked default_arguments(TemplateParameterList written,
                              ScratchFrame<TemplateParameter> *parameters);
    Checked template_head(syntax::TemplateHead written,
                          ScratchFrame<TemplateParameter> *parameters);
    Checked template_parameter(syntax::TemplateParameter written,
                               ScratchFrame<TemplateParameter> *parameters);
    Checked type_parameter(syntax::TypeParameter written,
                           ScratchFrame<TemplateParameter> *parameters);
    Checked non_type_parameter(syntax::ParameterDeclaration written,
                               ScratchFrame<TemplateParameter> *parameters);
    /* [temp.pre]/2: the declaration a template-declaration templates */
    void templated_simple_declaration(
        syntax::SimpleDeclaration written,
        const ScratchFrame<TemplateParameter> &parameters,
        TemplateConstraints constraints);
    /* [temp.static]/1: of a class template's static data member (the
       member function it may name instead is defined, never redeclared) */
    Checked static_member_definition(syntax::SimpleDeclaration written,
                                     QualifiedId id,
                                     syntax::InitDeclaratorParts parts);
    /* (member-definition.cpp) */
    Analysed<QualifiedRegion>
    member_region(syntax::NestedNameSpecifier written);
    Analysed<bool> own_head(QualifiedRegion region, SyntaxElement at);
    Checked static_outside_class(const DeclSpecifiers &specifiers);
    Checked function_template_storage(const DeclSpecifiers &specifiers);
    Checked template_redeclared(Template declared, Function pattern,
                                const DeclSpecifiers &specifiers, bool first);
    Scope head_scope(Scope target);
    void
    qualified_class_template(syntax::ClassSpecifier written, ClassHeadName name,
                             syntax::DeclSpecifierSeq specifiers,
                             const ScratchFrame<TemplateParameter> &parameters,
                             const TemplateConstraints &constraints);
    void templated_function_definition(
        syntax::FunctionDefinition written,
        const ScratchFrame<TemplateParameter> &parameters,
        TemplateConstraints constraints);
    /* one whose template-head is the function template's own, in the scope
       of its parameters */
    void function_template_definition(
        syntax::FunctionDefinition written,
        const ScratchFrame<TemplateParameter> &parameters,
        TemplateConstraints constraints);
    /* [temp.pre]: the template a declaration of this name declares, new
       or redeclared */
    Analysed<Template>
    template_named(SyntaxElement id, DeclarationKind templated,
                   const ScratchFrame<TemplateParameter> &parameters,
                   const TemplateConstraints &constraints, bool definition);
    Checked template_default_arguments(const DeclaratorMeaning &meaning,
                                       Optional<Template> earlier);
    /* [temp.over.link]/7: the function template a declaration with this
       template-head and declarator declares: an equivalent one declared
       before, or a new one, which overloads the others of the name */
    Analysed<Template>
    function_template_named(const DeclaratorMeaning &meaning,
                            const ScratchFrame<TemplateParameter> &parameters,
                            const TemplateConstraints &constraints,
                            bool definition,
                            Optional<Scope> befriended_in = none_value);
    /* [temp.over.link]/7: whether `earlier` and the declaration of
       `meaning` with `parameters` are equivalent */
    Equivalence equivalent_function_template(
        Template earlier, const DeclaratorMeaning &meaning,
        const ScratchFrame<TemplateParameter> &parameters,
        const TemplateConstraints &constraints, bool returns = true);
    Checked
    parameters_distinct(const ScratchFrame<TemplateParameter> &parameters);
    /* [temp.param]/14 */
    Checked defaults_in_order(const ScratchFrame<TemplateParameter> &parameters,
                              Optional<Template> earlier = none_value);
    /* [temp.class] */
    void class_template(syntax::DeclSpecifierSeq specifiers,
                        const ScratchFrame<TemplateParameter> &parameters,
                        const TemplateConstraints &constraints);
    /* [temp.over.link]/6 */
    Equivalence
    same_template_head(Template earlier,
                       const ScratchFrame<TemplateParameter> &parameters);

    /* [dcl.meaning]/1, [namespace.memdef]/2: the scope of the namespace a
       qualified declarator-id's nested-name-specifier nominates, which
       the declaration is analysed in */
    /* [temp.expl.spec], [temp.explicit], [temp.friend]/1: a declarator-id
       may be a template-id */
    bool reads_template_id() const
    {
        return instantiating || context.friend_declarator;
    }
    Analysed<Scope> declarator_qualifier(QualifiedId written,
                                         bool befriends = false);
    Failed unmatched_friend(SyntaxElement id, Name name);
    bool defines_no_default(const DeclaratorMeaning &meaning);
    void friend_member(SyntaxElement written, SyntaxElement id, Type type,
                       const DeclSpecifiers &flags);
    Checked friend_arguments(const DeclaratorMeaning &meaning, Scope region,
                             bool dependent_class,
                             OwnedArray<TemplateArgument> &given);
    Failed unmatched(SyntaxElement id, const DeclaratorMeaning &meaning,
                     Scope region);
    Analysed<Optional<Function>>
    befriend_named(Class befriending, Scope region, bool of_region,
                   const DeclaratorMeaning &meaning, SyntaxElement id,
                   Optional<CheckedSpan<const TemplateArgument>> given);
    /* [dcl.meaning]/1: "When the declarator-id is qualified, the
       declaration shall refer to a previously declared member of the
       class or namespace to which the qualifier refers": clang's errors
       when it does not, `declared` a new declaration of `id` */
    [[gnu::cold, gnu::noinline]] Failed
    no_previous_declaration(SyntaxElement id, bool function, bool definition);

    Context &context;
    /* [temp.mem]/1: the template-heads around the declaration being
       analysed */
    Optional<const TemplateHeads &> heads;
    /* the declaration being analysed has a qualified declarator-id, whose
       namespace analysis is in ([dcl.meaning]/1) */
    bool qualified_declarator = false;
    /* [dcl.fct]/21: a parameter's declarator is read, which may declare a
       pack */
    bool pack_declarator = false;
    /* [class.ctor]/1: the declarator being analysed declares a
       constructor: its declarator-id names the constructors */
    bool constructor_declarator = false;
    /* where the function being defined outside its class is (none: where it
       is declared) */
    Optional<Location> definition_at;
    /* [temp.explicit]/4: an explicit instantiation's declaration, whose
       elaborated-type-specifier or declarator-id may be a
       simple-template-id */
    bool instantiating = false;
    /* [temp.expl.spec]/17: the "template <>" of the explicit specialization
       being analysed (none: an explicit instantiation) */
    uint32_t specialization_heads = 0;
    /* ... and a member template of a class template's specialization is
       being declared by it */
    bool specializing_member_template = false;
    /* the name a function's declarator-id declares (a constructor's,
       [class.ctor]/1) */
    Name declared_name(SyntaxElement id);
    /* [class.ctor]/1: "in a member-declaration that belongs to the
       member-specification of a class or class template but is not a
       friend declaration ..., the id-expression is the injected-class-name
       of the immediately-enclosing entity" (or, out of the class, a
       qualified-id whose last name is): the declarator `meaning` declared
       in the current scope declares a constructor */
    bool names_constructor(const DeclaratorMeaning &meaning);
    /* [class.ctor]/1, [class.conv.fct]/1: a declarator without a
       type-specifier declares a constructor, a destructor or a conversion
       function (which constructor_declarator is no longer set for); false:
       this one declares none of them */
    bool names_typeless(const DeclaratorMeaning &meaning);
    /* a declaration of the conversion function to `type`: that type */
    Analysed<Type> conversion_function(ConversionFunctionId written, Type type,
                                       FunctionParameters parameters);
    Checked conversion_specifiers(const DeclSpecifiers &specifiers,
                                  SyntaxElement id);
    Analysed<Function>
    defaulted_after_declaration(syntax::FunctionBody written, Function function,
                                FunctionParameters parameters);
    /* [class.base.init]: a constructor's ctor-initializer, if written */
    Checked ctor_initializer(Function constructor, CtorInitializer written);
    Analysed<Declaration>
    initialized_subobject(Class of, const syntax::MemInitializerParts &parts);
    Checked delegation_ends(Function constructor, Class of);
    Checked mem_initializer(Class of, const syntax::MemInitializerParts &parts,
                            OwnedArray<Declaration> &initialized,
                            OwnedArray<Expression> &initializers);
    Analysed<Expression>
    subobject_initializer(Type type, const syntax::MemInitializerParts &parts,
                          bool base);
    /* the variable being analysed is a static data member declared in its
       class ([class.static.data]/3) */
    bool static_member_declaration = false;
    /* [class.union.anon]: the class-specifier to analyse is an anonymous
       union's or struct's */
    bool anonymous_body = false;
    /* the decl-specifier-seq a class-specifier is among, whose GNU
       attributes after it are the class's too (class_attributes) */
    SyntaxElement class_among;
    /* [temp.static]/1: where the names of a static data member's definition
       outside its class template are looked up: the template-head's
       parameters, then the class */
    Optional<Scope> member_head;
    /* the class being defined's default member initializers, deferred */
    /* (an array of its own: they are found under the scratch frames of
       the declarations that give them) */
    Optional<OwnedArray<DeferredInitializer> &> deferred_initializers;
    Optional<OwnedArray<DeferredDefault> &> deferred_defaults;
    Optional<OwnedArray<DeferredException> &> pending_exceptions;
    DeclaratorOf declarator_of = DeclaratorOf::Other;
    static DeclaratorOf declarator_of_member(const DeclSpecifiers &specifiers);
    Optional<OwnedArray<MemberFunctionBody> &> deferred_bodies;
    void member_body(const MemberFunctionBody &deferred, Scope around);
    Analysed<Expression> default_argument(SyntaxElement written, Type type);
    Scope parameters_until(Function function, uint32_t last);
    void
    deferred_default_arguments(Class of,
                               const OwnedArray<DeferredDefault> &deferred);
    /* [dcl.fct.default]/4: a redeclaration's default arguments added to
       `function`'s */
    bool is_memcpy(Function declared);
    Checked merge_default_arguments(Function function,
                                    FunctionParameters redeclared);
};

} // namespace cplusplus::sema2
