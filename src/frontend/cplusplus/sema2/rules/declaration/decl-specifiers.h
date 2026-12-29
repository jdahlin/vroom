/*
 * decl-specifiers.h: what the decl-specifiers say, [dcl.spec].
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"
#include "attributes.h"

namespace cplusplus::sema2
{

class DeferredMembers;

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

/* [dcl.spec]: what a declaration knows of its decl-specifier-seq before it is
   read; the type-ids in it start from the defaults */
struct SpecifiersPlace {
    /* a typedef-name's alignment, where another than its type's */
    Optional<AliasAlignment &> alias;
    /* ... and what its attributes say of its uses */
    Optional<UseAdvice &> advice;
    /* a parameter's: what GNU's attributes among them ask */
    Optional<AttributeEffects &> parameter;
    /* [dcl.spec.auto]/6: what is analysed, where a placeholder is not
       allowed, in clang's words */
    const char *without_placeholder = "here";
    /* [temp.res]/5: in no context where a dependent qualified name is taken
       for a type */
    bool needs_typename = false;
    /* [temp.explicit]/4: of an explicit instantiation */
    bool explicit_instantiation = false;
    /* [class.mem]/6: in a class being defined: what waits for the outermost
       of them to be complete */
    Optional<DeferredMembers &> deferred;
};

/* [dcl.spec]: the decl-specifiers that are no type-specifier and that
   analysis has rules for */
struct DeclSpecifiers {
    /* the decl-specifier-seq they were read from */
    SyntaxElement written;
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
    /* ... with const or volatile, of no type: ill-formed, in words that
       depend on the declarator */
    bool only_qualifiers = false;
    /* [impl.clang]: they name a type that no lookup finds, which was
       reported: a function's definition is analysed as of int, for the errors
       of the rest of it */
    bool type_unknown = false;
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
    /* [impl.clang]: Microsoft's __declspec(thread), which code may
       initialize as a thread_local's */
    bool thread_by_code = false;
    ThreadStorage thread_storage() const;
    /* [diff.cpp17.dcl.dcl]/1: register, in a declaration that may have it
       (clang's register variables, [ext:gnu_asm_labels]) */
    bool register_allowed = false;
    SyntaxElement register_;
    SyntaxElement placeholder;
    /* [diff.cpp03.dcl.dcl]/1: C++03's storage-class-specifier auto, beside a
       type-specifier (clang's extension) */
    SyntaxElement auto_storage;
    /* [dcl.type.auto.deduct]/6: its type-constraint, if any */
    SyntaxElement type_constraint;
    /* ... the type the specifiers name carries the type-constraint (not a
       parameter's or a template-parameter's, whose invented parameter
       introduces it) */
    bool constrains = true;
    /* [dcl.spec.auto]/7: the type the first declarator deduced
       (each declarator is analysed through a const view of these) */
    mutable Optional<Type> first_deduced;
    mutable SyntaxElement first_id;
    /* [ext:gnu_attributes]: what GNU's attributes among the specifiers ask
       of each entity declared */
    AttributeEffects effects;
    /* ... aligned of the typedef-name the type is */
    AliasAlignment alias;
    /* [class.union.anon]: a declaration that may be one of an anonymous
       union, and the class-specifier when it is */
    bool anonymous_allowed = false;
    SyntaxElement anonymous;
};

} // namespace cplusplus::sema2
