/*
 * variables.h: [dcl.pre]/11, [dcl.init] the variable an object declaration
 * declares, again or for the first time, and its initializer.
 */
#pragma once

#include "declarations.h"

namespace cplusplus::sema
{

class InitializationRules;

class VariableRules
{
  public:
    /* [class.static.data]: a static data member's declaration */
    struct MemberPlace {
        /* /3: in its class */
        bool in_class = false;
        /* [temp.static]/1: where the names of its definition outside its
           class template are looked up: the template-head's parameters, then
           the class */
        Optional<Scope> head;
    };
    explicit VariableRules(DeclarationRules &rules, MemberPlace place)
        : rules(rules), context(rules.context), place(place)
    {
    }
    explicit VariableRules(DeclarationRules &rules)
        : VariableRules(rules, MemberPlace())
    {
    }
    /* [dcl.type.class.deduct]/1: "deduced from the initializer" */
    struct DeducedClass {
        Type replacement;
        Optional<Expression> initial;
    };
    /* [dcl.type.auto.deduct]/2.1: the type deduced for a variable, the
       initializer it was deduced from, and the type written when each
       instantiation deduces it (`later`) */
    struct DeducedVariable {
        Type type;
        Optional<Expression> initial;
        Optional<Type> later;
    };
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
        /* [ext:gnu_attributes] no_destroy: its destructor is not used */
        bool destruction_omitted = false;
        /* [ext:microsoft_declspec] dllimport */
        bool imported = false;
        bool has_constexpr() const
        {
            return specifiers.constexpr_.kind != ConstexprKind::None;
        }
        bool is_constexpr() const
        {
            return specifiers.constexpr_.kind == ConstexprKind::Constexpr;
        }
    };
    /* [dcl.init]/7: `type`, default-initialized at `at` */
    static Checked const_initialized(Context &context, Location at, Type type,
                                     ConstexprKind constexpr_kind);
    /* [stmt.pre]/4: the variable a condition declares, in the current
       scope */
    Analysed<Variable> condition_variable(ConditionDeclaration written);
    Analysed<Variable> initialized_variable(const NamedDeclaration &declared,
                                            Expression element);
    /* a placeholder deduced where no typedef-name's alignment is kept, of
       an initializer that has or may have one: refused */
    Checked alias_not_kept(Location at, Type deduced, Expression initial);
    /* a variable of a deduced type keeps its initializer's */
    Checked deduced_alias(Variable variable);
    /* [ext:gnu_asm_labels] (GCC manual 6.48.5.1): the register `label` of a
       register variable that is not automatic */
    Checked global_register(Variable variable, Name label);
    /* [ext:gnu_attributes]: what the attributes of a variable's
       declaration ask, given to it */
    Checked variable_effects(Variable variable,
                             const AttributeEffects &effects);
    [[gnu::cold, gnu::noinline]] Failed incomplete_variable(SyntaxElement id,
                                                            Type type);
    Checked reference_initialized(SyntaxElement id, Type type,
                                  bool initialized);
    Checked thread_redeclared(const DeclSpecifiers &specifiers,
                              SyntaxElement id, Variable earlier);
    /* [dcl.pre]/11: the variable an object declaration defines */
    /* [dcl.constexpr]/1, /10: a variable may be constexpr, then
       initialized, never consteval */
    Checked constexpr_variable(SyntaxElement id, Type type,
                               ConstexprSpecifier constexpr_, bool initialized);
    /* (`omitted`: it is declared no_destroy) */
    Analysed<Variable> destroyed(SyntaxElement id, Variable defined,
                                 bool omitted = false);
    Analysed<DeducedClass>
    deduced_class_variable(SyntaxElement id, Type declared,
                           const DeclSpecifiers &specifiers,
                           SyntaxElement initializer);
    /* (`asked`: by the declaration's attributes) */
    Analysed<Variable> variable_definition(SyntaxElement id, Type type,
                                           const DeclSpecifiers &specifiers,
                                           SyntaxElement initializer,
                                           const SymbolAttributes &asked = {});
    Checked initialized_variable(const ObjectDeclaration &object, Type type,
                                 Variable variable,
                                 Optional<Expression> deduced);
    Checked in_class_initializer(SyntaxElement id, Type type,
                                 ConstexprSpecifier constexpr_,
                                 SyntaxElement initializer);
    Checked initialized_in_its_class(Location at, Type type);
    /* [basic.link]/6: the variable that a template's block-scope
       declaration `pattern` declares in a specialization, of `type` there */
    Analysed<Variable> instantiated_block_variable(Variable pattern, Type type);
    /* [dcl.stc]: a redeclaration of a variable */
    bool differ_in_bound(Type earlier, Type later);
    Analysed<Variable> variable_redeclaration(SyntaxElement id,
                                              Variable earlier, Type type,
                                              bool static_, bool defines,
                                              bool constexpr_);

  private:
    /* ... but for the alignment a deduced type keeps */
    Analysed<Variable> variable_defined(SyntaxElement id, Type type,
                                        const DeclSpecifiers &specifiers,
                                        SyntaxElement initializer,
                                        const SymbolAttributes &asked);
    Analysed<DeducedVariable> deduced_variable(SyntaxElement id, Type type,
                                               const DeclSpecifiers &specifiers,
                                               SyntaxElement initializer);
    ObjectDeclaration object_declaration(SyntaxElement id,
                                         const DeclSpecifiers &specifiers,
                                         SyntaxElement initializer,
                                         const SymbolAttributes &asked);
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
    Location constinit_place(const ObjectDeclaration &object,
                             Variable variable);
    Analysed<Variable> default_initialized(const ObjectDeclaration &object,
                                           Type type, Variable variable);
    bool initialized_in_class(SyntaxElement id);
    Analysed<Variable> block_variable(SyntaxElement id, Type type,
                                      const DeclSpecifiers &specifiers);
    DeclarationRules &rules;
    Context &context;
    const MemberPlace place;
};

} // namespace cplusplus::sema
