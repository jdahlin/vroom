/*
 * variable.h: [basic.pre]/6 the semantic model's variables
 * (doc/PLAN-sema.md): "A variable is introduced by the declaration of a
 * reference other than a non-static data member or of an object."
 */
#pragma once

#include "declaration.h"
#include "expression.h"
#include "instantiation.h"

namespace cplusplus::sema
{

/* [basic.stc]/1: the storage durations of the model's variables (no
   thread or dynamic one yet) */
enum class StorageDuration : uint8_t { Automatic, Static };

/* [basic.stc.thread]: one object for each thread, declared thread_local; or
   [ext:gnu_thread_local], [ext:clang_c11_thread_local] __thread or
   _Thread_local, whose initialization is constant and destruction trivial */
enum class ThreadStorage : uint8_t { None, Static, Dynamic };

/* what a variable's declaration says of it */
struct VariableSpecifics {
    /* [basic.stc.static]/1, [basic.stc.auto]/1 */
    StorageDuration duration = StorageDuration::Static;
    /* [dcl.constexpr]/10 */
    bool constexpr_ = false;
    /* [basic.link]/3.1: declared static at namespace scope */
    bool internal = false;
    /* [dcl.pre]/11: not an extern declaration without an initializer */
    bool defined = false;
    /* [dcl.inline]/3: declared inline */
    bool inline_ = false;
    /* [dcl.constinit]/1 */
    bool constinit_ = false;
    /* (`duration` is Static: its name, linkage and initialization are such
       a one's) */
    ThreadStorage thread_ = ThreadStorage::None;
    /* Variable::is_copied_array() */
    bool copied_array = false;
};

/* [expr.const]/2: what the evaluation of a variable's initializer has
   found, kept so that each read does not evaluate it again */
enum class ConstantState : uint8_t {
    Unknown,
    /* its initializer is being evaluated: a read of it now is a cycle
       (`const int a = a;`), no constant */
    Evaluating,
    Constant,
    NotConstant,
    /* [temp.dep.constexpr]/2.6: "initialized with an expression that is
       value-dependent": its value is each instantiation's */
    Dependent,
    /* [impl.clang]: its initializer, well-formed itself, was refused: what
       reads the variable is not diagnosed */
    Refused,
};

class Variable : public Declaration
{
    SEMA_HANDLE_OPTIONAL(Variable)
    Variable(const Storage &storage, DeclarationIndex record)
        : Declaration(storage, record)
    {
    }
    /* [dcl.pre]/9: the type its decl-specifiers and declarator describe */
    Type type() const;
    /* [dcl.spec.auto]/1: of a templated variable whose placeholder type an
       instantiation deduces (type() is dependent), the type declared */
    Type declared_type() const;
    /* [dcl.struct.bind]: of a structured binding, the lvalue its name
       denotes: part of the object of a variable before it, no object of its
       own */
    Optional<Expression> binding() const;
    /* ... /4: of the variable one element of a tuple-like class is held in,
       the structured binding that names it, declared right after it */
    Optional<Variable> held_binding() const;
    /* [basic.def]: where it is defined (where(): first declared) */
    Location definition_where() const;
    /* [dcl.init]: the value its initializer gives it; none: it is
       default-initialized ([dcl.init]/12) */
    Optional<Expression> initializer() const;
    /* [dcl.constexpr]/10: declared constexpr, so const */
    bool is_constexpr() const;
    /* [dcl.constinit]/1: a declaration of it has the specifier */
    bool is_constinit() const;
    /* [dcl.struct.bind]/1: the implementation's reference to the array that
       the next variable copies, within that one's full-expression */
    bool is_copied_array() const;
    /* [basic.stc.thread]/1: declared thread_local */
    bool is_thread_local() const;
    ThreadStorage thread_storage() const;
    /* [dcl.inline]/3: an inline variable, of one address in every
       translation unit (/6) */
    bool is_inline() const;
    /* [temp.spec]/4: of a variable template's specialization, which it
       is */
    Optional<Specialization> specialization() const;
    /* [temp.static]/1: a static data member of a class template, defined
       outside it, and initialized there (what an instantiation of the class
       does not have: [temp.inst]/3) */
    /* declared as an array of unknown bound, completed since */
    bool is_completed_array() const;
    bool is_defined_outside() const;
    bool is_initialized_outside() const;
    /* [temp.inst]/3: the definition of a static data member of a class
       template specialization, instantiated where it is used */
    Instantiation instantiation() const;
    /* [temp.expl.spec], [temp.explicit]: declared so */
    Explicitly explicitly() const;
    /* [temp.param]/8: of a template parameter object, its value: a pack of
       its type, then its scalar subobjects' values in order, bases before
       members; before a union's, the position of its active member (0:
       none) */
    Optional<Specialization> parameter_object() const;
    /* [expr.const]/3: "constexpr or ... of non-volatile const-qualified
       integral or enumeration type" (no reference or enumeration yet):
       usable in constant expressions when its initializer is a constant
       expression (/4) */
    bool is_potentially_constant() const;
    /* its initializer's constant value, once evaluated: constant_value()
       is read only when Constant */
    ConstantState constant_state() const;
    /* [class.temporary]/7: a for-range-initializer's variable, for as long
       as which every temporary of its initializer lives */
    bool keeps_temporaries() const;
    /* [impl.clang] -Wunused-variable: its name is used, in an unevaluated
       operand too */
    bool is_referenced() const;
    /* [impl.clang] -Wuninitialized: a statement `x = ...;` of the block that
       declares it is the first to name it */
    bool is_assigned_first() const;
    /* ... and perhaps its own initializer names it */
    bool names_itself() const;
    /* whether it was written with an initializer that is ill-formed, and
       reported: it has no initializer() */
    bool is_initializer_refused() const;
    /* [dcl.init]/16: of a placeholder type an instantiation deduces, whether
       its initializer is written T x(a) or T x{a} */
    bool is_directly_initialized() const;
    uint64_t constant_value() const;
    /* [basic.stc] */
    StorageDuration storage_duration() const;
    /* [basic.align]/1: the alignment of the object it is: its type's, what
       its declaration asks for ([dcl.align]), and the target's for a large
       array; none where its type is incomplete */
    Optional<uint64_t> object_alignment(const Context &context) const;

  private:
    /* its record, read (storage/model.cpp, where its queries are) */
    inline const auto &record() const;
};

} // namespace cplusplus::sema
