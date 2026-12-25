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

class DeferredAccessCheck;
class DeferredMembers;
class QualifiedRegion;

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

/* [class.pre]/1: class-key ::= class | struct | union (none: another
   keyword) */
Optional<ClassKey> class_key(SyntaxElement keyword);
Checked no_template_parameter(Context &context, SyntaxElement id);
/* ... which the declaration of `name` in the current scope would redeclare:
   reported, and declared all the same */
void redeclared_parameter(Context &context, Location at, Name name);
Failed tag_mismatch(Context &context, syntax::ElaboratedClassSpecifier written,
                    Class named);

/* [class.mem]/6: a member function's body, analysed once its class is
   complete (the declaration's analysis is done; the body is kept as the
   grammar's production) */
struct MemberFunctionBody {
    Function function;
    FunctionParameters parameters;
    syntax::FunctionBody body;
    /* [class.friend]/7: a friend defined in a class is in its lexical
       scope, which its function's scope (the namespace) is not */
    Optional<Scope> lexical;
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

/* the access a member-specification gives its using-declarators,
   [class.access]/1, and whether an access-specifier wrote it */
struct MemberAccessGiven {
    MemberAccess access;
    bool written;
};

/* [dcl.struct.bind]/1: a name of the identifier-list */
struct BoundName {
    Name name;
    Location where;
    /* [ext:clang_structured_binding_packs]: `... name` */
    bool pack = false;
};

/* [dcl.spec.auto]/2: a function parameter's placeholder */
struct PlaceholderParameter {
    SyntaxElement placeholder;
    bool pack = false;
};

/* [dcl.fct]/18: the placeholders of the function template whose declarator is
   analysed, and its template parameters */
struct AbbreviatedHead {
    const ScratchFrame<PlaceholderParameter> &placeholders;
    ScratchFrame<TemplateParameter> &parameters;
};

/* the class template `name` of namespace std (none: it has none) */
Optional<Template> std_class_template(Context &context, const char *name);

class DeclarationRules
{
  public:
    Analysed<RangeDeclaration>
    range_declaration(cplusplus::ForRangeDeclaration written);
    explicit DeclarationRules(Context &context) : context(context)
    {
    }
    /* [basic.link]/1: the translation unit's declarations, in order */
    void translation_unit(syntax::TranslationUnit written);
    /* [dcl.pre]/1: a declaration of the translation unit */
    void declaration(syntax::Declaration written);
    void analyse_declaration(syntax::Declaration written);
    /* [dcl.pre]: a simple-declaration */
    Checked simple_declaration(syntax::SimpleDeclaration written);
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
    /* [namespace.def] */
    void named_namespace_definition(syntax::NamedNamespaceDefinition written);
    void nested_namespace_definition(syntax::NestedNamespaceDefinition written);
    Analysed<Type> range_bindings(cplusplus::ForRangeDeclaration written,
                                  ScratchFrame<BoundName> *names);
    /* [ext:clang_vla] the number of elements a variable bound folds to */
    Optional<uint32_t> folded_bound(Expression bound);
    /* (placeholder: a trailing-return-type may have one) */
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
    /* what of a declaration's typedef-name an expression may carry on
       from `declared` */
    void carry_alias(Type declared, AliasAlignment alias,
                     bool function = false);
    /* what `meaning`'s entity takes of the alignment of the typedef-name
       its type `specified` was written as, added to its effects */
    Checked take_alias(DeclaratorMeaning &meaning, Type specified,
                       AliasAlignment alias, bool object);
    /* [dcl.type.decltype]/1 */
    Analysed<Type>
    decltype_specifier(DecltypeSpecifier written,
                       Optional<AliasAlignment &> alias = none_value);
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

    Analysed<FunctionParameters> lambda_parameters(LambdaDeclarator written,
                                                   FunctionParameters list);

  private:
    /* the operations that share a declaration's state (below) */
    friend class ClassRules;
    friend class ConstraintRules;
    friend class ConstructorInitializerRules;
    friend class ConversionFunctionRules;
    friend class EnumerationRules;
    friend class FriendRules;
    friend class FunctionDefinitionRules;
    friend class FunctionRules;
    friend class LambdaRules;
    friend class MemberRules;
    friend class SpecializationRules;
    friend class TemplateArgumentRules;
    friend class TemplateDeclarationRules;
    friend class TemplateParameterRules;
    friend class VariableRules;
    friend class VariableTemplateRules;
    Checked only_type_specifiers(const DeclSpecifiers &specifiers,
                                 const char *what);
    /* [dcl.spec]: the type the decl-specifier-seq specifies, also a
       defining-type-specifier-seq or type-specifier-seq: the parse keeps
       from them what they cannot hold (`specifiers`: where typedef,
       constexpr or consteval may appear, set from them) */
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

  public:
    /* [ext:clang_bit_int]: _BitInt(N) */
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
    Failed names_no_function(SyntaxElement id, Name name,
                             Optional<Type> converted_to = none_value);
    void declarators_without_type(SyntaxElement list,
                                  const DeclSpecifiers &specifiers);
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

  public:
    /* [expr.type.conv]/1: the type `written` names, or the placeholder for
       one */
    Analysed<Type> converted_type(SyntaxElement written);

  private:
    /* [dcl.decl], [dcl.meaning] (`composed`: `specified` is no longer the decl-specifier-seq's type
       but one an enclosing declarator made of it ([dcl.ref]/6 collapses
       only a reference a typedef-name denotes)) */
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
    [[gnu::cold]] Failed qualified_member(QualifiedId written);
    SyntaxElement extra_qualification(QualifiedId written);
    /* whether d1 of `d1 ( parameter-declaration-clause )` is the
       declarator-id, so that a function is declared */
    bool declares_function(SyntaxElement d1);
    /* [expr.prim.this]/2: the type of `*this` in a declarator of
       parameters `list` */
    Optional<Type> declarator_object(const FunctionParameters &list);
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
    /* "function of (parameters) returning T", whose exception specification
       must be known */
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
    /* until its trailing_constraint adds their type-constraints */
    Optional<const AbbreviatedHead &> abbreviated_head;
    /* [dcl.spec.auto]/2: the invented template parameter the next parameter
       with auto declares (none: auto is refused) */
    Optional<TemplateParameterPosition> invented;
    /* a parameter's: what GNU's attributes among its specifiers ask */
    Optional<AttributeEffects &> parameter_effects;
    /* [dcl.decl]/3: one init-declarator of a declaration whose
       decl-specifiers specify `type` */
    Checked init_declarator(Type type, SyntaxElement written,
                            const DeclSpecifiers &specifiers,
                            SyntaxElement requires_clause = {});
    /* [dcl.typedef]: the typedef-name a declarator of a typedef
       declaration declares */
    Checked typedef_name(SyntaxElement written, Type type,
                         const DeclSpecifiers &specifiers);
    Checked constructor_specifiers(const DeclSpecifiers &specifiers,
                                   const DeclaratorMeaning &meaning);
    /* what only some declarations may have: each form asks for those it may
       not (simple-declaration.cpp).  virtual, explicit and friend are a
       member-declaration's functions'; constinit, thread_local and mutable a
       variable's or a data member's */
    Checked not_member_function(const DeclSpecifiers &specifiers);
    Checked not_mutable(const DeclSpecifiers &specifiers, SyntaxElement at);
    /* [dcl.constinit]/1: a function is not declared constinit */
    Checked not_constinit(const DeclSpecifiers &specifiers);
    /* `specifier`, a thread_local, __thread or _Thread_local, as written */
    const char *thread_word(SyntaxElement specifier) const;
    Checked thread_specifier(SyntaxElement specifier,
                             Optional<DeclSpecifiers &> specifiers);
    /* [dcl.stc]/1: nor thread_local, nor a non-static data member */
    Checked not_thread_local(const DeclSpecifiers &specifiers);
    /* [ext:gnu_typeof] */
    Analysed<Type>
    typeof_specifier(SyntaxElement written,
                     Optional<AliasAlignment &> alias = none_value);
    /* [dcl.struct.bind] (structured-binding.cpp) */
    Checked structured_binding(syntax::SimpleDeclaration written);
    template <class Written>
    Analysed<Type> bound_names(Written written, Type type, bool constrained,
                               ScratchFrame<BoundName> *names);
    /* [basic.scope.block]/2: an error when the name redeclares a
       parameter in the function's outermost block */
    Checked parameter_not_redeclared(SyntaxElement id);
    Checked controlling_not_redeclared(SyntaxElement id);

    void unnamed_namespace_definition(UnnamedNamespaceDefinition written);
    void nested_namespace(const ScratchFrame<syntax::NestedNamespace> &path,
                          uint32_t i, Optional<syntax::DeclarationSeq> body);
    /* [namespace.def]/3: the declarations of a namespace-body */
    void namespace_body(Namespace entered,
                        Optional<syntax::DeclarationSeq> declarations);

    void dynamic_exceptions(SyntaxElement written, FunctionParameters &list);
    Checked unexpected_exceptions(Location at, const FunctionParameters &list);
    [[nodiscard]] Checked one_explicit(DeclSpecifiers &specifiers,
                                       SyntaxElement specifier, bool condition);
    [[nodiscard]] Checked explicit_specifier(ExplicitSpecifier written,
                                             DeclSpecifiers &specifiers);
    void declared_explicit(Function declared, const DeclSpecifiers &specifiers);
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

  public:
    /* [temp.expl.spec], [temp.explicit], [temp.friend]/1: a declarator-id
       may be a template-id */
    bool reads_template_id() const
    {
        return instantiating || context.friend_declarator;
    }
    void qualified_in_own_namespace(SyntaxElement name, Scope named);
    /* what the declarator-id is of */
    enum class QualifiedOf : uint8_t { Declaration, Friend, Instantiation };
    /* [dcl.meaning]/1, [namespace.memdef]/2: the scope of the namespace a
       qualified declarator-id's nested-name-specifier nominates, which
       the declaration is analysed in */
    Analysed<Scope>
    declarator_qualifier(QualifiedId written,
                         QualifiedOf declared = QualifiedOf::Declaration);
    Checked template_id_declared(QualifiedId written, SyntaxElement id);
    Checked declarator_region(QualifiedId written, SyntaxElement identifier,
                              const QualifiedRegion &region, bool befriends);
    Analysed<Scope> enclosed_by(Scope here, Scope nominated,
                                SyntaxElement identifier, Name name);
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
    /* [temp.explicit]/4: an explicit instantiation's declaration, whose
       elaborated-type-specifier or declarator-id may be a
       simple-template-id */
    bool instantiating = false;
    /* [temp.expl.spec]/17: the "template <>" of the explicit specialization
       being analysed (none: an explicit instantiation) */
    uint32_t specialization_heads = 0;
    /* ... the outermost of them */
    SyntaxElement specialization_head;
    /* ... and a member template of a class template's specialization is
       being declared by it */
    bool specializing_member_template = false;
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
    /* [basic.lookup.unqual]/10: of a friend's template-id: the class granting
       friendship, whose names its template-arguments are, not those of the
       region the friend is in */
    Optional<Scope> friend_arguments_scope;
    /* [temp.res]/5: the specifiers analysed are in no context where a
       dependent qualified name is taken for a type */
    bool needs_typename = false;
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
    /* the variable being analysed is a static data member declared in its
       class ([class.static.data]/3) */
    bool static_member_declaration = false;
    /* [temp.static]/1: where the names of a static data member's definition
       outside its class template are looked up: the template-head's
       parameters, then the class */
    Optional<Scope> member_head;
    /* [class.mem]/6: what waits for the outermost class being defined to be
       complete (none: no class is) */
    Optional<DeferredMembers &> deferred_members;
    /* [expr.const]/13: the default arguments are of an immediate function,
       whose parameter scope is an immediate function context */
    bool immediate_arguments = false;
    DeclaratorOf declarator_of = DeclaratorOf::Other;
    static DeclaratorOf declarator_of_member(const DeclSpecifiers &specifiers);
    friend class DeferredMembers;
    Analysed<Expression> default_argument(SyntaxElement written, Type type);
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
