/*
 * source-location.h: [ext:clang_source_location] the source location
 * builtins' values (doc/PLAN-sema2-migration.md, "The remaining programs").
 */
#pragma once

#include "expression.h"
#include "location.h"

namespace cplusplus::sema2
{

enum class SourceLocationKind : uint8_t {
    File,
    FileName,
    Function,
    Signature, /* __builtin_FUNCSIG(), of -fms-extensions */
    Line,
    Column,
    Object, /* __builtin_source_location() */
    /* [dcl.fct.def.general]/8 __func__ (and clang's __FUNCTION__) and
       [ext:clang_predefined_names] __PRETTY_FUNCTION__: an array that names
       the place it is written at */
    Func,
    PrettyFunction,
    /* [impl.clang] -fms-extensions' __FUNCSIG__ and, of -fms-compatibility,
       __FUNCTION__: the signature and the qualified name as Microsoft's
       compiler spells them */
    MicrosoftSignature,
    MicrosoftFunction,
};

/* an expression the rules made as a builtin's value: a use of the default
   argument or default member initializer it is in makes it again for the
   place that uses it */
struct SourceLocationUse {
    ExpressionIndex node;
    SourceLocationKind which{};
    /* the builtin's own place, and the place its value names */
    Location written, at;
    /* the function that place is in (an implicit constructor's: its
       class), none at namespace scope */
    Optional<DeclarationIndex> in;
};

/* a default member initializer as the constructor `of` uses it (none:
   the implicit default constructor), its builtins naming the
   constructor */
struct BoundInitializer {
    Optional<DeclarationIndex> of;
    DeclarationIndex member;
    ExpressionIndex value;
};

} // namespace cplusplus::sema2
