/*
 * declarations.h: the rules of [dcl] (doc/PLAN-sema2.md).
 */
#pragma once

#include "../../context/context.h"
#include "../../model/template.h"
#include "../../syntax/syntax.h"
#include "attributes.h"
#include "decl-specifiers.h"
#include "declarator-meaning.h"
#include "nullability.h"
#include "simple-type-keywords.h"

namespace cplusplus::sema2
{

class ImpliedChecks;

class QualifiedRegion;

class DeferredAccessCheck;
class Substitution;
struct Qualifier;

class InitializationRules;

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
Checked no_template_parameter(Context &context, SyntaxElement id);
/* ... which the declaration of `name` in the current scope would redeclare:
   reported, and declared all the same */
void redeclared_parameter(Context &context, Location at, Name name);
Failed tag_mismatch(Context &context, syntax::ElaboratedClassSpecifier written,
                    Class named);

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
    /* ... or the locks a thread-safety attribute of the member names */
    SyntaxElement locks;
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
    Parameter,
    Exception,
    Typedef,
    Friend,
    NonStaticMember,
    StaticMember,
};

/* [class.mem]/7: a default argument written in a class, analysed once the
   outermost class around it is complete */
struct DeferredDefault {
    SyntaxElement initializer;
    /* the parameter, by its place in the list that is of the region `list` */
    ScopeIndex list;
    uint32_t parameter = 0;
    /* the function declared with that list, and the scope its declarator is
       in (bind_default_arguments; none: no function was, and nothing uses
       it) */
    Optional<Function> function;
    Optional<Scope> around;
};

/* [temp.param]: the position of the next parameter of the template-head
   being read in the scope `current`, after `parameters` */
TemplateParameterPosition
next_template_position(Scope current,
                       const ScratchFrame<TemplateParameter> &parameters);
/* [dcl.type.auto.deduct]/4: `p` with `u` in the place of its placeholder */
Type with_placeholder(Context &context, Location at, Type p, Type u);
/* [temp.deduct.type]/8: the part of `a` that stands where `p`, a declared
   type, has its placeholder (none: the two are not of one form) */
Optional<Type> placeholder_part(Context &context, Type p, Type a);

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

/* a keyword that is a nullability or a calling convention: which, its
   spelling says (without -fms-extensions both are one kind) */
bool is_convention_or_nullability(SyntaxElement keyword);
/* [ext:microsoft_calling_convention]: true when `keyword` names a calling
   convention or a pointer's size, what it asks checked (declarator.cpp) */
Analysed<bool> calling_convention(Context &context, SyntaxElement keyword);

/* [ext:gnu_attributes] what of `asked`, the alignment of the typedef-name
   `specified` was written as, an entity of type `declared` keeps */
AliasAlignment kept_alias(Type specified, Type declared, AliasAlignment asked);
/* [ext:gnu_attributes] [impl.clang] the alignment a typedef-name gave the
   type of `e`, as clang's types keep it (none: not kept here, and `e` may
   carry one) */
Optional<AliasAlignment> expression_alias(const Context &context, Expression e);
/* `named` is the alignment `type` has by itself: a cast to it realigns
   nothing */
bool own_alignment(const Context &context, Type type, AliasAlignment named);

/* [namespace.udecl]/14: `id` conflicts with what `using_` introduced */
Failed using_conflict(Context &context, Location id, LookupEntry using_);
/* ... of a class or enumeration `name` declared in the current scope */
Checked type_after_using(Context &context, SyntaxElement id, Name name);
/* [dcl.fct.default]/4: a parameter after one with a default argument has
   one, or is a pack or expanded from one */
Checked defaults_to_the_end(Context &context, ParameterList parameters);
/* ... the default arguments a redeclaration adds to those of `function` in
   the same scope */
Checked merge_default_arguments(Context &context, Function function,
                                FunctionParameters redeclared);
/* ... whether or not every parameter after them has one */
Checked add_default_arguments(Context &context, Function function,
                              FunctionParameters redeclared);
/* `id`, at namespace scope, declares `earlier` again: attached to the same
   module ([basic.link]/10), and exported only if it was ([module.interface]/6).
   (The second is reported alone: it is that entity still.) */
Checked redeclared_in_module(Context &context, SyntaxElement id,
                             Declaration earlier);
/* `id` declares a member of a class, outside it: [module.interface]/1's
   export-declaration exports names of namespace scope */
void member_not_exported(Context &context, SyntaxElement id);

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
    /* [class.virtual]/2, /4, /17: what the functions of `of` and of its
       bases override, once it is complete */
    static void completed_overriders(Context &context, Class of);
    /* [impl.clang] the static member function `f` of `of` would override a
       virtual function if it were not static */
    static Checked static_overrides_none(Context &context, Function f,
                                         Class of);
    /* [dcl.init]/7: `type`, default-initialized at `at` */
    static Checked const_initialized(Context &context, Location at, Type type,
                                     ConstexprKind constexpr_kind);
    /* [temp.inst]/3: a class template's member enumeration, instantiated */
    Checked instantiated_enumeration(Substitution &substitution,
                                     Enumeration pattern);
    /* ... and its enumerator-list's */
    Analysed<Enumeration> member_enumeration_definition(EnumSpecifier written);
    Analysed<Enumeration> instantiated_head(Substitution &substitution,
                                            Enumeration pattern);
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
    Checked flexible_array_members(Class defined);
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
    /* a kept one's condition with an instantiation's arguments (`written`
       0: constrained aliases' checks, [temp.names]/7) */
    Checked instantiated_assertion(uint32_t written, Expression condition,
                                   Location at);
    /* [class.conv.fct]/1: the type a conversion-function-id converts to */
    Analysed<Type> conversion_type(ConversionFunctionId written);
    Checked static_assert_holds(StaticAssertDeclaration written,
                                Expression analysed);
    /* [module.interface]/1: an export-declaration */
    void export_declaration(ExportDeclaration written);
    /* ... what was declared after `last`, exported */
    void exported_names(Optional<Declaration> last);
    /* [module.interface]/5: a using-declarator that names `target` */
    Checked exported_target(SyntaxElement id, Declaration target);
    /* [module.unit]: the purview a module-declaration begins */
    void module_purview(ModuleDeclaration written);
    /* [module.import]: a module-import-declaration, and a module that no
       compiled interface is found of */
    void module_import(ModuleImportDeclaration written);
    void module_not_found(SyntaxElement written, Name module);
    bool module_missing = false;
    /* [module.private.frag]/1: ... and its private module fragment */
    void private_fragment(PrivateModuleFragment written);
    /* [dcl.link]: a linkage-specification */
    void linkage_specification(LinkageSpecification written);
    /* [dcl.typedef]/2: an alias-declaration */
    Checked alias_declaration(syntax::AliasDeclaration written);
    Analysed<Type> alias_type(syntax::AliasDeclaration written,
                              Optional<AliasAlignment &> alias = none_value);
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
    /* (`nested`: a nested-requirement's, whose packs an expansion around the
       requires-expression may expand) */
    Analysed<Expression> clause_expression(SyntaxElement written,
                                           bool nested = false);
    /* `atom` and what its constrained alias templates require, the
       obligations of `checks`: [temp.constr.atomic]/3 makes a failed one
       "not satisfied" */
    Analysed<Expression> with_implied(Expression atom, ImpliedChecks &checks);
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
    Analysed<Enumeration> enumeration_named(ElaboratedEnumSpecifier written,
                                            bool using_enum);
    Analysed<Enumeration>
    enumeration_of_template_id(ElaboratedEnumSpecifier written);
    Checked enumerators_used(Enumeration named, Location at,
                             Optional<MemberAccessGiven> member);
    Checked enumerator_used(Enumerator e, Location at,
                            Optional<MemberAccessGiven> member);
    bool record_member_enumerator_using(
        const Context::MemberEnumeratorUsing &written);
    /* a using-declarator of an enumerator in a class: `qualifier` its
       nested-name-specifier's owner */
    Checked member_enumerator_declarator(Location at, Enumerator e,
                                         Optional<DeclarationIndex> qualifier,
                                         MemberAccessGiven access);
    bool names_enumerator(Class base, Name name, Location at);
    /* [namespace.udecl]/5: "A using-declaration shall not name a
       template-id." (clang's words) */
    [[nodiscard]] Failed template_id_named(UsingDeclarator written);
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
    /* [over.oper]: an operator function's declaration */
    Checked literal_operator(Location id, ParameterList parameters,
                             bool member);
    Checked postfix_parameter(Name name, ParameterList parameters, bool member);
    Failed names_no_function(SyntaxElement id, Name name,
                             Optional<Type> converted_to = none_value);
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
        /* [ext:clang_structured_binding_packs]: `... name` */
        bool pack = false;
    };
    Analysed<Type> range_bindings(cplusplus::ForRangeDeclaration written,
                                  ScratchFrame<BoundName> *names);
    /* [dcl.struct.bind]/1: the initializer of the bindings being made has
       the form = E: an array's elements are copy-initialized */
    bool copies_elements = false;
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
    /* [ext:clang_vla] the number of elements a variable bound folds to */
    Optional<uint32_t> folded_bound(Expression bound);
    Analysed<Type> type_id(SyntaxElement written, bool placeholder = false,
                           Optional<AliasAlignment &> alias = none_value);
    /* [temp.res]/5: a type-id where only a type can be: typename may be
       left out ([impl.clang]: of the builtins' too) */
    Analysed<Type> only_type_id(SyntaxElement written);
    /* the type of a type-id's specifiers, and with its declarator's; and
       the alignment of the typedef-name written */
    struct NamedType {
        Type specified = Type::fundamental(FundamentalType::Void);
        Type type = specified;
        AliasAlignment alias;
    };
    Checked named_type(SyntaxElement specifiers, SyntaxElement abstract,
                       Optional<DeclSpecifiers &> allowed, NamedType &named);
    Checked aligned_elements(SyntaxElement at, Type specified, Type declared,
                             AliasAlignment alias);
    /* ... of an array of `element` */
    Checked aligned_element(SyntaxElement at, Type element, uint32_t alignment);
    /* a placeholder deduced where no typedef-name's alignment is kept, of
       an initializer that has or may have one: refused */
    Checked alias_not_kept(Location at, Type deduced, Expression initial);
    /* a variable of a deduced type keeps its initializer's */
    Checked deduced_alias(Variable variable);
    /* what of a declaration's typedef-name an expression may carry on
       from `declared` */
    void carry_alias(Type declared, AliasAlignment alias,
                     bool function = false);
    /* what `meaning`'s entity takes of the alignment of the typedef-name
       its type `specified` was written as, added to its effects */
    Checked take_alias(DeclaratorMeaning &meaning, Type specified,
                       AliasAlignment alias, bool object);
    /* how many of `of`'s parameters after the first `first` take default
       arguments where a template-id gives `written` */
    static uint16_t
    defaulted_arguments(Template of, const ScratchFrame<SyntaxElement> &written,
                        uint32_t first = 0);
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
    /* [temp.names]/4 (clang's words): `<` after a member of a dependent
       type is a template-argument-list only after template */
    Checked after_template_keyword(SyntaxElement name);
    /* [temp.dep]: the name `written` as a member of the dependent type
       `qualifier` (the placeholder: of a dependent object), a
       DependentName type */
    Analysed<Type> written_member_name(Type qualifier,
                                       syntax::UnqualifiedName written);
    /* [temp.arg]/1: the arguments `list` of a template-id whose template
       is not known yet (a name of a dependent type or object), each read
       by its written form, kept as one list
       (Specializations::pack) */
    /* (`of`, a template that took them: each is read as the kind of its
       parameter, still unconverted) */
    Analysed<SpecializationIndex>
    dependent_arguments(SyntaxElement list, Optional<Template> of = none_value);
    /* [dcl.type.decltype]/1 */
    Analysed<Type>
    decltype_specifier(DecltypeSpecifier written,
                       Optional<AliasAlignment &> alias = none_value);
    /* [temp.names]/1: the class a class template's template-id names */
    Analysed<Type> template_id_type(SimpleTemplateId written,
                                    Optional<AliasAlignment &> alias = {});
    Analysed<Type> builtin_template_id(SimpleTemplateId written);
    /* (`written_as`: of an alias template with dependent arguments, the
       template-id itself) */
    Analysed<Type>
    template_id_type(SimpleTemplateId written, Template of,
                     Optional<AliasAlignment &> alias = {},
                     Optional<Optional<SpecializationIndex> &> written_as = {});
    /* [dcl.type.simple]: the type one simple-type-specifier names (of
       [expr.type.conv]) */
    Analysed<Type>
    simple_type_specifier(SyntaxElement written,
                          Optional<AliasAlignment &> alias = none_value);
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
    Checked new_alignment(SyntaxElement at, Type specified, Type built,
                          AliasAlignment alias, bool array);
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
    Checked no_c_linkage(syntax::TemplateDeclaration written,
                         SyntaxElement declaration,
                         const ScratchFrame<TemplateParameter> &parameters);
    Analysed<bool>
    heads_of_classes(SyntaxElement declaration,
                     const ScratchFrame<TemplateParameter> &parameters);
    /* the access a member declared here has ([temp.deduct.guide]/3) */
    Optional<MemberAccess> guide_access;
    void deduction_guide(DeductionGuide written,
                         const ScratchFrame<TemplateParameter> &parameters,
                         const TemplateConstraints &constraints);
    void
    templated_declaration(SyntaxElement declaration,
                          const ScratchFrame<TemplateParameter> &parameters,
                          const TemplateConstraints &constraints);
    bool kept_by_class_template(Template of);
    Checked initialized_in_class(Template of,
                                 CheckedSpan<const TemplateArgument> arguments,
                                 SyntaxElement at);
    bool dependent(Specialization made);
    bool names_class(SyntaxElement id);
    bool named_as_class(SyntaxElement id);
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
                       Optional<AliasAlignment &> alias = none_value);
    /* [dcl.spec]: what the decl-specifiers of one sequence read so far
       say */
    struct SpecifiersSoFar {
        SyntaxRef written;
        bool declarators = false;
        Optional<DeclSpecifiers &> specifiers;
        Nullability nullability;
        /* a typedef-name's alignment, where another than its type's */
        AliasAlignment alias;
        SimpleTypeKeywords keywords;
        /* [dcl.type.cv]/1, and where restrict is written */
        CvQualifiers cv;
        SyntaxElement restrict_;
        /* the type a class-specifier, an elaborated-type-specifier or a
           type-name ([dcl.type.simple]) names */
        Optional<Type> named;
        /* ... a class template's name, whose arguments are deduced */
        SyntaxElement class_template;
        SyntaxElement bit_int;
        SyntaxElement atomic;
        SyntaxElement ptrauth;
        AttributeEffects::VectorSize vector;
        AttributeEffects::AddressSpace space;
        bool befriends = false;
        bool class_defined = false;
        bool decltype_auto = false;
    };
    Checked decl_specifier(SyntaxElement specifier, SpecifiersSoFar &seq);
    static void take_made_type(AttributeEffects &effects, SpecifiersSoFar &seq);
    Checked type_attributes(SyntaxElement specifier, SpecifiersSoFar &seq);
    Checked gnu_attributes(SyntaxElement specifier, SpecifiersSoFar &seq);
    Checked placeholder_specifier(SyntaxElement specifier, const char *word,
                                  SpecifiersSoFar &seq);
    Checked type_name_specifier(SyntaxElement specifier, SpecifiersSoFar &seq);
    Analysed<Type> named_type_specifier(SyntaxElement specifier,
                                        SpecifiersSoFar &seq);
    Analysed<Type> class_among_specifiers(ClassSpecifier written,
                                          SpecifiersSoFar &seq);
    Checked keyword_specifier(SyntaxElement specifier, SpecifiersSoFar &seq);
    Checked simple_type_keyword(SyntaxElement specifier, SpecifiersSoFar &seq);
    Checked specifiers_combine(SyntaxRef written,
                               const DeclSpecifiers &specifiers);
    Analysed<Type> specified_type(SpecifiersSoFar &seq);
    Checked restrict_applies(const SpecifiersSoFar &seq);
    Analysed<Type> placeholder_type(const SpecifiersSoFar &seq,
                                    const DeclSpecifiers &specifiers);
    /* [dcl.spec.auto]/1: `base`, auto or decltype(auto), with the
       type-constraint `written` */
    Analysed<Type> constrained_auto(SyntaxElement written, Type base);
    /* [ext:clang_pack_indexing]: `name`...[N] as a type */
    Analysed<Type> pack_index_specifier(ClangPackIndexSpecifier written);
    /* [ext:clang_atomic] (atomic-type.cpp) */
    Analysed<Type> atomic_specifier(ClangAtomicTypeSpecifier written);
    /* [ext:clang_bit_int]: _BitInt(N) */
  public:
    Analysed<Type> bit_int_of_width(Expression value, bool is_unsigned,
                                    Location at);

  private:
    Analysed<Type> bit_int_specifier(ClangBitIntTypeSpecifier written,
                                     bool is_unsigned);
    Analysed<Type> atomic_qualified(SyntaxElement written, Type type);
    /* [ext:clang_ptrauth_qualifier] (ptrauth-qualifier.cpp): `written`, a
       qualifier of `type` */
    void ptrauth_qualifier(SyntaxElement written, Type type);
    Analysed<Optional<common::Int128>> ptrauth_argument(SyntaxElement written);
    /* [dcl.type.class.deduct]/1: where the template-name of a class template
       is a placeholder for a class deduced */
    bool deduces_class = false;
    Analysed<Type> template_as_type(SyntaxElement identifier, Template of);
    Analysed<Type> found_type(SyntaxElement identifier, Declaration found,
                              Optional<AliasAlignment &> alias);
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
    composed_declarator(SyntaxElement written, Type specified, bool composed);
    /* ... of a declaration that is no pack's: its type names none
       unexpanded, [temp.variadic]/7 */
    Analysed<DeclaratorMeaning> declarator(SyntaxElement written,
                                           Type specified);
    Analysed<DeclaratorMeaning> parameter_declarator(SyntaxElement written,
                                                     Type specified);
    /* `declared`: takes what an attribute of the ptr-operator asks of the
       function declared */
    Analysed<Type>
    ptr_operator(syntax::PtrOperator written, Type operand, bool composed,
                 Optional<AttributeEffects &> declared = none_value);
    Analysed<Type>
    array_suffixes(const ScratchFrame<syntax::DeclaratorSuffix> &suffixes,
                   SyntaxElement declared, Type element);
    /* [dcl.name]: the type an abstract-declarator makes of `specified` */
    Analysed<Type> abstract_declarator(SyntaxElement written, Type specified,
                                       bool composed = false);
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
    [[gnu::cold]] Failed qualified_member(QualifiedId written);
    SyntaxElement extra_qualification(QualifiedId written);
    /* whether d1 of `d1 ( parameter-declaration-clause )` is the
       declarator-id, so that a function is declared */
    bool declares_function(SyntaxElement d1);
    /* [expr.prim.this]/2: the type of `*this` in a declarator of
       parameters `list` */
    Optional<Type> declarator_object(const FunctionParameters &list);
    /* "function of (parameters) returning T", whose exception specification
       must be known */
    Analysed<Type> trailing_type_id(SyntaxRef written,
                                    TrailingAbstractDeclarator abstract);
    Analysed<Type> trailing_type(Type specified,
                                 TrailingAbstractDeclarator abstract);
    Failed placeholder_misplaced(SyntaxElement at, const char *word);
    /* [dcl.spec.auto]/6: what is analysed, where a placeholder is not
       allowed, in clang's words */
    const char *placeholder_place = "here";
    /* [temp.param]/6.4: a template-parameter's type, whose trailing return
       types may contain a placeholder too */
    bool trailing_placeholder = false;
    /* [dcl.spec.auto]/7: a declarator beside others */
    Checked alone_in_group(const DeclSpecifiers &specifiers,
                           const ScratchFrame<SyntaxElement> &declarators);
    Analysed<Type> function_type(SyntaxElement at, Type returns,
                                 FunctionParameters parameters);
    /* [dcl.type]/1, [stmt.pre]/4: `written` defines no type in `where`, "a
       condition" */
    Checked defines_no_type(SyntaxElement written, const char *where);
    /* ... in a function's prototype */
    bool prototype_scope = false;
    /* the decl-specifier-seq analysed last, and its type: that of the
       declarators whose types are made of it */
    SyntaxElement specifiers_written;
    Optional<Type> specifiers_type;
    /* [dcl.fct]/13: "Types shall not be defined in return or parameter
       types." */
    Checked result_defines_no_type(Type returned);
    /* P0847R7 (C++23): the `this` at `at` of a parameter `written` after
       those of `before`; ... the member function it declares */
    Checked explicit_object_parameter(SyntaxElement at,
                                      syntax::ParameterDeclaration written,
                                      const FunctionParameters &before);
    Checked explicit_object_member(const DeclaratorMeaning &meaning,
                                   bool static_, bool virtual_);
    /* (`adjoining`: an ellipsis follows without a comma; whether it
       declares a pack) */
    [[nodiscard]] bool keep_aliases(syntax::ParameterDeclaration written,
                                    Location where);
    Analysed<bool> parameter_declaration(syntax::ParameterDeclaration written,
                                         FunctionParameters &list,
                                         bool adjoining);
    /* ... its steps */
    struct WrittenParameter;
    Checked declared_parameter(WrittenParameter &p,
                               const DeclSpecifiers &specifiers);
    Checked invented_parameter(WrittenParameter &p, SyntaxElement generic,
                               bool adjoining);
    Checked parameter_adjusted(WrittenParameter &p, SyntaxElement object,
                               bool adjoining);
    Checked parameter_attributes(WrittenParameter &p);
    void name_parameter(WrittenParameter &p);
    Checked parameter_default(WrittenParameter &p, uint32_t position);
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
    /* a parameter's: what GNU's attributes among its specifiers ask */
    Optional<AttributeEffects &> parameter_effects;
    /* the variable being declared is dllimport */
    bool imported_declaration = false;
    /* the variable being declared is no_destroy */
    bool destruction_omitted = false;
    /* [dcl.fct]/8, [basic.link]/11: a redeclaration's is the earlier's */
    /* (`nothrow`: the later declaration has GNU's attribute) */
    Checked same_exception_specification(SyntaxElement id, Function earlier,
                                         ParameterList later,
                                         bool nothrow = false);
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
    /* [ext:gnu_attributes]: cleanup (cleanup-attribute.cpp): the function
       `written` names, for `variable`; its parameter checked; and an
       instantiation's of its pattern's */
    Checked cleanup_of(Variable variable, SyntaxElement written);
    Checked cleanup_compatible(Variable variable, Function f, Location at);

  public:
    bool declared_here(Function function) const;
    static bool has_dependent_type(Function function);
    /* [temp.inst]/1: the block-scope declaration of a function in a
       template's specialization, `pattern` the template's */
    Analysed<Function>
    instantiated_block_function(Function pattern, Type returns,
                                const FunctionParameters &made);
    Checked cleanup_instantiated(Variable pattern, Variable made);

  private:
    /* a message's string-literal, its text without its quotes appended to
       `message`; false for one with a prefix or an escape */
    static bool message_text(Context &context, SyntaxElement literal,
                             common::Buffer *message);
    [[gnu::cold, gnu::noinline]] Failed
    static_assert_failed(StaticAssertDeclaration written, Expression condition);
    [[gnu::cold, gnu::noinline]] Failed incomplete_variable(SyntaxElement id,
                                                            Type type);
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
    /* what only some declarations may have: each form asks for those it may
       not (simple-declaration.cpp).  virtual, explicit and friend are a
       member-declaration's functions'; constinit, thread_local and mutable a
       variable's or a data member's */
    Checked not_member_function(const DeclSpecifiers &specifiers);
    Checked not_mutable(const DeclSpecifiers &specifiers, SyntaxElement at);
    Checked reference_initialized(SyntaxElement id, Type type,
                                  bool initialized);
    Checked not_constinit(const DeclSpecifiers &specifiers);
    /* `specifier`, a thread_local, __thread or _Thread_local, as written */
    const char *thread_word(SyntaxElement specifier) const;
    Checked thread_specifier(SyntaxElement specifier,
                             Optional<DeclSpecifiers &> specifiers);
    /* [dcl.stc]/1: nor thread_local, nor a non-static data member */
    Checked not_thread_local(const DeclSpecifiers &specifiers);
    Checked thread_redeclared(const DeclSpecifiers &specifiers,
                              SyntaxElement id, Variable earlier);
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
    /* ... its steps */
    struct WrittenFunction;
    Checked no_object_qualifiers(const DeclaratorMeaning &meaning,
                                 Type returns);
    Analysed<bool> declares_main(const WrittenFunction &written);
    Analysed<Optional<Function>> same_function(const WrittenFunction &written,
                                               Declaration previous,
                                               LookupEntry entry);
    Checked redeclared_function(const WrittenFunction &written,
                                Function earlier);
    Checked revealed_friend(const WrittenFunction &written, Function hidden);
    Analysed<Function> first_declared_function(const WrittenFunction &written,
                                               bool is_main);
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
    /* ... but for the alignment a deduced type keeps */
    Analysed<Variable> variable_defined(SyntaxElement id, Type type,
                                        const DeclSpecifiers &specifiers,
                                        SyntaxElement initializer);
    /* [dcl.type.auto.deduct]/2.1: the type deduced for a variable, the
       initializer it was deduced from, and the type written when each
       instantiation deduces it (`later`) */
    struct DeducedVariable {
        Type type;
        Optional<Expression> initial;
        Optional<Type> later;
    };
    Analysed<DeducedVariable> deduced_variable(SyntaxElement id, Type type,
                                               const DeclSpecifiers &specifiers,
                                               SyntaxElement initializer);
    /* [dcl.pre]/11: an object declaration, by its specifiers and where it
       is written */
    struct ObjectDeclaration {
        SyntaxElement id;
        Name name;
        SyntaxElement initializer;
        const DeclSpecifiers &specifiers;
        bool block = false;
        bool static_ = false;
        bool extern_ = false;
        bool inline_ = false;
        /* a static data member's, in its class or out of it */
        bool class_member = false;
        /* ... whose declaration in the class has the initializer */
        bool in_class = false;
        bool defines = false;
        bool has_constexpr() const
        {
            return specifiers.constexpr_.kind != ConstexprKind::None;
        }
        bool is_constexpr() const
        {
            return specifiers.constexpr_.kind == ConstexprKind::Constexpr;
        }
    };
    ObjectDeclaration object_declaration(SyntaxElement id,
                                         const DeclSpecifiers &specifiers,
                                         SyntaxElement initializer);
    Checked object_specifiers(const ObjectDeclaration &object);
    Analysed<Type> variable_bound(const ObjectDeclaration &object, Type type);
    Checked object_type(const ObjectDeclaration &object, Type type);
    Analysed<Optional<Variable>>
    redundant_redeclaration(const ObjectDeclaration &object, Type type);
    Checked initializer_required(const ObjectDeclaration &object, Type type);
    Analysed<Optional<Variable>>
    earlier_variable(const ObjectDeclaration &object);
    Analysed<Variable> redeclared_variable(const ObjectDeclaration &object,
                                           Type type, Variable earlier);
    Analysed<Variable> first_declared(const ObjectDeclaration &object,
                                      Type type);
    Checked constant_enough(InitializationRules &initialization,
                            const ObjectDeclaration &object, Variable variable,
                            Expression value);
    Analysed<Variable> default_initialized(const ObjectDeclaration &object,
                                           Type type, Variable variable);
    Checked initialized_variable(const ObjectDeclaration &object, Type type,
                                 Variable variable,
                                 Optional<Expression> deduced);
    bool initialized_in_class(SyntaxElement id);
    Checked in_class_initializer(SyntaxElement id, Type type,
                                 ConstexprSpecifier constexpr_,
                                 SyntaxElement initializer);

  public:
    Checked initialized_in_its_class(Location at, Type type);

  private:
    /* [ext:gnu_typeof] */
    Analysed<Type>
    typeof_specifier(SyntaxElement written,
                     Optional<AliasAlignment &> alias = none_value);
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
                          const ScratchFrame<BoundName> &written,
                          ScratchFrame<BoundName> &each);
    Checked known_bindings(Location at, Expression initial,
                           const ScratchFrame<BoundName> &names);
    Checked bind_elements(Variable e, const VariableSpecifics &specifics,
                          const ScratchFrame<BoundName> &names);
    static Optional<Class> class_of_members(Class c, Optional<Class> &other);
    Analysed<Optional<Class>> members_bound(Location at, Type type, Class c,
                                            ScratchFrame<DataMember> &members);

  public:
    Analysed<Optional<uint64_t>> binding_size(Location at, Type type);

  private:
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
    /* [dcl.type.auto.deduct]/6 */
    Checked placeholder_constraint_holds(Location at, Type declared,
                                         Type deduced);
    Analysed<Deduction> unconstrained_type(Location at, Optional<Name> variable,
                                           Type declared, Expression initial);
    Analysed<Deduction> deduced_type(SyntaxElement id, Type declared,
                                     Expression initial)
    {
        return deduced_type(context.location(id), context.name(id), declared,
                            initial);
    }
    /* [dcl.stc]: a redeclaration of a variable */
    bool differ_in_bound(Type earlier, Type later);
    Analysed<Variable> variable_redeclaration(SyntaxElement id,
                                              Variable earlier, Type type,
                                              bool static_, bool defines,
                                              bool constexpr_);
    /* [dcl.fct.def.delete]/1: `function` defined as deleted */
    Analysed<Function> deleted_definition(syntax::FunctionBody written,
                                          Function function, bool redeclared);
    /* [dcl.fct.def.default]/1: the error for what may not be defaulted */
    [[gnu::cold, gnu::noinline]] Failed
    not_defaulted(syntax::FunctionBody written, bool comparison = false);
    /* ... `function`, explicitly defaulted, has a special member function's
       type */
    /* `at`: this declaration, the function's `first` or a later one */
    Checked special_member(syntax::FunctionBody written, Function function,
                           Class of, Location at, bool first_declared);
    Analysed<Function> defaulted_definition(syntax::FunctionBody written,
                                            Function function, Class of,
                                            bool first = true);
    /* [dcl.fct.def.general]/1: function-body */
    /* (defined: the function the body defines; none for a template's) */
    Analysed<Statement> function_body(syntax::FunctionBody written,
                                      Type return_type,
                                      FunctionParameters parameters,
                                      Optional<Function> defined);
    Analysed<Statement> function_body_statement(syntax::FunctionBody written,
                                                Type return_type,
                                                FunctionParameters parameters,
                                                Optional<Function> defined);
    /* [dcl.constexpr]/6: the function whose body was just analysed
       (`complete`: without an error) returns something */
    Checked constexpr_result(Function f, bool complete, bool diagnosed);
    /* [basic.scope.block]/2: an error when the name redeclares a
       parameter in the function's outermost block */
    Checked parameter_not_redeclared(SyntaxElement id);
    Checked controlling_not_redeclared(SyntaxElement id);

    void unnamed_namespace_definition(UnnamedNamespaceDefinition written);
    /* [namespace.memdef]/3: the function of `name` and `parameters` that
       `target` has, a friend's not yet declared there too
       (block-declaration.cpp) */
    Optional<Function> earlier_function(Scope target, Name name,
                                        ParameterList parameters);
    static void members_named_as_class(Context &context, Class defined);
    /* [over.load]/2.1, [dcl.constexpr]/1, [except.spec]: a friend or
       block-scope declaration of `earlier` agrees with it */
    Checked redeclares(SyntaxElement id, Function earlier, Type returns,
                       ParameterList parameters, ConstexprKind constexpr_);
    /* [basic.link]/6: the member of the innermost enclosing namespace a
       block-scope declaration names (block-declaration.cpp) */
    Analysed<Function> block_function(const DeclaratorMeaning &meaning,
                                      Type returns,
                                      const DeclSpecifiers &specifiers);
    Analysed<Variable> block_variable(SyntaxElement id, Type type);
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
    void dynamic_exceptions(SyntaxElement written, FunctionParameters &list);
    [[nodiscard]] Checked one_explicit(DeclSpecifiers &specifiers,
                                       SyntaxElement specifier, bool condition);
    [[nodiscard]] Checked explicit_specifier(ExplicitSpecifier written,
                                             DeclSpecifiers &specifiers);
    void declared_explicit(Function declared, const DeclSpecifiers &specifiers);
    void preferred_names(Template of, const AttributeEffects &effects);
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
    Analysed<Type> friend_enumeration(ElaboratedEnumSpecifier written);
    void elaborated_enum_key(SyntaxElement key);
    Analysed<Enumeration> enumeration_head(const syntax::EnumHeadParts &head,
                                           bool defining);
    Analysed<FundamentalType> enum_base(SyntaxElement base, bool scoped,
                                        Optional<Type> &dependent);
    Analysed<FundamentalType> underlying_of(Type named, Location at);
    Checked redeclares(const syntax::EnumHeadParts &head, FundamentalType fixed,
                       Optional<Type> dependent, Enumeration earlier,
                       bool defining);
    Analysed<Type>
    qualified_type_name(SimpleTypeName written,
                        Optional<AliasAlignment &> alias = none_value);
    Analysed<Type> typename_specifier(TypenameSpecifier written);
    /* what a name that may name a constructor is written as, after which
       keyword */
    struct ConstructorNameContext {
        bool template_name = false;
        bool typename_ = false;
        bool template_ = false;
        /* only a class can be named: a base, a friend */
        bool class_name = false;
    };
    static bool is_dependent_base(Class derived, Type type);
    Checked no_constructor_name(SyntaxElement identifier,
                                QualifiedRegion region,
                                const LookupResult &found,
                                ConstructorNameContext in);
    Analysed<Type> type_named_in(NestedNameSpecifier qualifier,
                                 SyntaxElement identifier,
                                 SimpleTemplateId template_id,
                                 ConstructorNameContext in_context,
                                 Optional<AliasAlignment &> alias = none_value);
    /* [dcl.type.simple]: the class a type-name names */
    /* (`required`: a decl-specifier, where nothing but a type can be) */
    Analysed<Type> type_name(SyntaxElement identifier,
                             Optional<AliasAlignment &> alias = none_value,
                             bool required = false);
    /* [class.mem] */
    void member_specification(syntax::MemberSpecification written,
                              ScratchFrame<MemberFunctionBody> *bodies);
    /* [temp.mem]/1: a member template of the class being defined */
    /* (its pattern's body, for the class's caller to analyse once the
       class is complete) */
    Optional<MemberFunctionBody>
    member_template(syntax::TemplateDeclaration written);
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
    Checked
    explicit_function_specialization(FunctionDefinition written,
                                     Optional<MemberFunctionBody> &deferred);
    Checked template_headers(Scope member_of, bool templated, SyntaxElement at);
    Checked abbreviated_specialization(ExplicitSpecialization written,
                                       SyntaxElement declared);
    Checked same_alignment(SyntaxElement at, Class of,
                           const AttributeEffects &effects);
    Optional<SyntaxElement>
    sole_class_specifier(syntax::DeclSpecifierSeq specifiers);
    bool extraneous_head(syntax::TemplateDeclaration outer);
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
    Checked specialized_typeless(const DeclSpecifiers &specifiers,
                                 const DeclaratorMeaning &meaning,
                                 Scope target);
    Analysed<Function> specialized_function(const DeclaratorMeaning &meaning,
                                            const DeclSpecifiers &specifiers);
    Checked specialized_static_member(const DeclaratorMeaning &meaning,
                                      const DeclSpecifiers &specifiers,
                                      SyntaxElement initializer);
    /* (none: one was there already) */
    Analysed<Optional<Declaration>> unresolved_introduced(Location at,
                                                          Name name);
    /* the attributes after a using-declarator that `listed` keeps and
       those before its declaration, but
       using_if_exists none that would change something: whether it is
       there */
    Analysed<bool> using_if_exists(const syntax::ListedUsing &listed,
                                   const AttributeEffects &leading);
    Checked using_declarator(UsingDeclarator written, bool typename_,
                             bool if_exists);
    Checked member_using_declarator(UsingDeclarator written,
                                    MemberAccessGiven access, bool pack,
                                    bool if_exists);
    /* the members `name` of `base`, a base class of the class whose scope is
       current, introduced in it */
    Checked introduce_members(Location at, Class base, Name name,
                              bool typename_, MemberAccessGiven access,
                              Optional<Type> conversion = none_value,
                              bool if_exists = false);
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
    Checked specialized_in_scope(Template of, SyntaxElement name,
                                 const char *form = "specialization");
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
    /* [class.mem]/1: a virt-specifier-seq's override and final */
    void virt_specifiers(SyntaxElement seq, VirtualSpecifiers &out);
    void member_declaration(syntax::MemberSimpleDeclaration written);
    /* [class.friend] (friends.cpp) */
    void friend_declaration(syntax::MemberSimpleDeclaration written, Type type,
                            const DeclSpecifiers &flags,
                            const ScratchFrame<SyntaxElement> &declarators);
    bool befriends_implicit_member(SyntaxElement id,
                                   const DeclaratorMeaning &meaning,
                                   Scope region, ConstexprKind written);
    Checked only_friend_declaration(SyntaxElement id, Function earlier,
                                    ParameterList parameters);
    Analysed<Function> friend_function(const DeclaratorMeaning &meaning,
                                       Class befriending,
                                       const DeclSpecifiers &flags,
                                       bool defines = false);
    Analysed<Type> friend_class(syntax::ElaboratedClassSpecifier written);
    /* [temp.mem]/1: `inner`, a member template below another head `outer` */
    Optional<MemberFunctionBody>
    nested_member_template(syntax::TemplateDeclaration outer,
                           syntax::TemplateDeclaration inner);
    Failed extraneous_member_head();
    /* [temp.friend]/5: a friend that is a member of a dependent class, whose
       head has `parameters` */
    void unsupported_friend(SyntaxElement at, Type of,
                            const ScratchFrame<TemplateParameter> &parameters,
                            bool is_class);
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
    void befriend_type(SyntaxElement written, Type type);
    void friend_types(ClangFriendTypeDeclaration written);
    void templated_friend_types(ClangFriendTypeDeclaration written,
                                const ScratchFrame<TemplateParameter> &own);
    /* [temp.inst]/3 (friends.cpp) */
    Checked instantiated_friend(Substitution &substitution, Class made,
                                Declaration member);

  private:
    Checked base_clause(Class derived, BaseClause written);
    Checked base_specifier(Class derived,
                           const syntax::BaseSpecifierParts &parts,
                           OwnedArray<DependentBaseRecord> &dependent,
                           uint32_t &written_before);
    Checked add_base_class(Class derived,
                           const syntax::BaseSpecifierParts &parts, Type type,
                           MemberAccess access, uint32_t &written_before);
    Checked bit_field(const syntax::MemberDeclaratorParts &parts, Type type,
                      const DeclSpecifiers &flags,
                      const SymbolAttributes &asked);
    Analysed<Expression>
    bit_field_width(const syntax::MemberDeclaratorParts &parts);

  public:
    Analysed<Optional<int64_t>> width_value(Location at, Expression prvalue);

  private:
    Checked unnamed_bit_field(const syntax::MemberDeclaratorParts &parts,
                              Type type, const DeclSpecifiers &flags,
                              const SymbolAttributes &asked);

  public:
    Checked check_bit_field(Location at, Name name, Type type,
                            Optional<int64_t> width);
    /* [class.union.anon] (rules/class/anonymous-unions.cpp): the unnamed
       object of `type`, the class of the class-specifier
       `specifiers.anonymous`: a member of the class being defined, or a
       variable of the namespace or block */
    Checked anonymous_object(Type type, const DeclSpecifiers &specifiers);
    Checked anonymous_variable(Class c, Type type,
                               const DeclSpecifiers &specifiers);
    /* [class.union.anon]/4: at most one variant member of the union `defined` has
       a default member initializer */
    Checked one_variant_initializer(
        Class defined, const OwnedArray<DeferredInitializer> &initializers);
    void property_member(DeclaratorMeaning meaning, Type type,
                         const DeclSpecifiers &flags,
                         const syntax::MemberDeclaratorParts &parts);
    void member_declarator(SyntaxElement member, SyntaxElement requires_clause,
                           Type type, const DeclSpecifiers &flags);
    /* ... each kind of member */
    void member_bit_field(SyntaxElement member, SyntaxElement gnu,
                          AttributeEffects own,
                          const syntax::MemberDeclaratorParts &parts, Type type,
                          const DeclSpecifiers &flags);
    void member_function_declarator(const DeclaratorMeaning &meaning,
                                    const DeclSpecifiers &flags,
                                    const VirtualSpecifiers &virtuals);
    void static_member_declarator(const DeclaratorMeaning &meaning,
                                  const syntax::MemberDeclaratorParts &parts,
                                  const DeclSpecifiers &flags);
    void data_member_declarator(const DeclaratorMeaning &meaning,
                                const syntax::MemberDeclaratorParts &parts,
                                const DeclSpecifiers &flags);
    Analysed<DataMember> data_member(SyntaxElement id, Type type,
                                     bool mutable_);
    /* [temp.param] */
    /* [temp.arg]: one template-argument, for `of`'s parameter `i`; `as`,
       the kind to read it as, whatever `of` and `unknown` say */
    Checked braced_template_argument(Optional<Template> of, uint32_t i,
                                     BracedInitList argument, bool unknown,
                                     ScratchFrame<TemplateArgument> &out);
    Checked template_argument(Optional<Template> of, uint32_t i,
                              SyntaxElement argument, bool unknown,
                              ScratchFrame<TemplateArgument> &out,
                              Optional<TemplateParameterKind> as = none_value);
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
    Failures
    no_member_defaults(const ScratchFrame<TemplateParameter> &parameters);
    Analysed<bool> own_head(QualifiedRegion region, SyntaxElement at);
    Checked function_template_storage(const DeclSpecifiers &specifiers);
    void storage_outside_class(const DeclSpecifiers &specifiers, Class of,
                               DeclarationKind kind);
    void storage_of_specialization(const DeclSpecifiers &specifiers);
    Scope head_scope(Scope target);
    void
    qualified_class_template(syntax::ClassSpecifier written, ClassHeadName name,
                             syntax::DeclSpecifierSeq specifiers,
                             const ScratchFrame<TemplateParameter> &parameters,
                             const TemplateConstraints &constraints);
    bool encloses_primary(SimpleTemplateId id, QualifiedRegion region);
    void qualified_partial_declaration(
        syntax::ElaboratedClassSpecifier written, SimpleTemplateId id,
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
    void qualified_in_own_namespace(SyntaxElement name, Scope named);
    /* what the declarator-id is of */
    enum class QualifiedOf : uint8_t { Declaration, Friend, Instantiation };
    Analysed<Scope>
    declarator_qualifier(QualifiedId written,
                         QualifiedOf declared = QualifiedOf::Declaration);
    Checked template_id_declared(QualifiedId written, SyntaxElement id);
    Checked declarator_region(QualifiedId written, SyntaxElement identifier,
                              const QualifiedRegion &region, bool befriends);
    Analysed<Scope> enclosed_by(Scope here, Scope nominated,
                                SyntaxElement identifier, Name name);
    Failed unmatched_friend(SyntaxElement id, Name name);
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
    no_previous_declaration(const DeclaratorMeaning &meaning, bool function,
                            bool definition);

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
    /* the last decl-specifiers without a type, which was reported
       ([impl.clang]: a function's definition and a parameter are analysed
       as of int) */
    bool type_missing = false;
    /* [impl.clang]: the last decl-specifiers name a type that no lookup
       finds, which was reported: the declaration is analysed as of int, for
       the errors of the rest of it */
    bool type_unknown = false;
    /* ... of the function being defined */
    bool return_unknown = false;
    void declarators_without_type(SyntaxElement list,
                                  const DeclSpecifiers &specifiers);
    /* [temp.res]/5: the specifiers analysed are in no context where a
       dependent qualified name is taken for a type */
    bool needs_typename = false;
    /* ... the outermost of them */
    SyntaxElement specialization_head;
    /* ... and a member template of a class template's specialization is
       being declared by it */
    bool specializing_member_template = false;
    /* [basic.lookup.unqual]/10: of a friend's template-id: the class granting
       friendship, whose names its template-arguments are, not those of the
       region the friend is in */
    Optional<Scope> friend_arguments_scope;
    /* [temp.friend]/5: the first of the template-heads before the one of the
       member template being analysed (none: it is the only one) */
    SyntaxElement first_member_head;
    /* the name a declarator declares (a constructor's, [class.ctor]/1);
       `id`: the name in its declarator-id, without template arguments */
    Name declared_name(const DeclaratorMeaning &meaning, SyntaxElement id);
    Name declared_name(const DeclaratorMeaning &meaning)
    {
        return declared_name(meaning, meaning.id);
    }
    /* [class.ctor]/1, [class.dtor]/1, [class.conv.fct]/1: only a
       constructor, a destructor or a conversion function has a declarator
       without a type-specifier (`typeless`); false: this one declares none
       of them */
    bool names_typeless(bool typeless, const DeclaratorMeaning &meaning);
    [[gnu::cold]] Failed no_constructor(const DeclaratorMeaning &meaning);
    Checked constexpr_nothing(const DeclSpecifiers &specifiers, Type type);
    [[gnu::cold]] Failed unspecialized(SyntaxElement id, SyntaxElement name);
    void unused_register(SyntaxElement specifier);
    Checked names_parameter_type(syntax::ParameterDeclaration written);
    [[gnu::cold]] Failed
    other_template_head(SyntaxElement id, Template earlier,
                        const ScratchFrame<TemplateParameter> &parameters);
    /* ... with the template-parameters of `earlier` and other constraints,
       in a type-constraint or the requires-clause */
    [[gnu::cold]] Context::OtherConstraints
    other_constraints(SyntaxElement id, Template earlier,
                      const ScratchFrame<TemplateParameter> &parameters,
                      const TemplateConstraints &constraints);
    [[gnu::cold]] static Failed
    constraints_differ(Context &context, Template earlier,
                       Context::OtherConstraints of);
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

  public:
    /* [class.base.init]/2: whether a mem-initializer may designate `named`
       in a constructor of `of`: itself, or a direct or virtual base */
    static bool initializable_class(Class of, Class named);
    /* [class.base.init]/4, /13: `target` is not among the subobjects
       `initialized` already, nor another member of a union of one of them;
       asked again of a specialization's */
    Checked initialized_once(Location at, Declaration target,
                             const OwnedArray<Declaration> &initialized);

  private:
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
    /* [expr.const]/13: the default arguments are of an immediate function,
       whose parameter scope is an immediate function context */
    bool immediate_arguments = false;
    Optional<OwnedArray<DeferredException> &> pending_exceptions;
    DeclaratorOf declarator_of = DeclaratorOf::Other;
    static DeclaratorOf declarator_of_member(const DeclSpecifiers &specifiers);
    Optional<OwnedArray<MemberFunctionBody> &> deferred_bodies;
    void member_body(const MemberFunctionBody &deferred, Scope around);
    Analysed<Expression> default_argument(SyntaxElement written, Type type);
    /* `declared`, just declared in the current scope with the parameters
       `list`, is the function whose deferred default arguments they have */
    void bind_default_arguments(Function declared,
                                const FunctionParameters &list);
    void deferred_default_arguments(const OwnedArray<DeferredDefault> &pending);
    uint32_t
    function_default_arguments(const OwnedArray<DeferredDefault> &pending,
                               uint32_t first);
};

/* [ext:clang_using_declarator_attributes]: an attribute-specifier-seq of a
   using-declaration, which the standard's grammar has none of */
void using_attribute_extension(Context &context, SyntaxElement written);

/* [dcl.constexpr]/1: "If any declaration of a function or function template
   has a constexpr or consteval specifier, then all its declarations shall
   contain the same specifier." (clang's words) */
Checked same_constexpr(Context &context, SyntaxElement id, Function earlier,
                       ConstexprKind written);

} // namespace cplusplus::sema2
