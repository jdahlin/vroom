/*
 * declaration.h: [basic.pre], [dcl.pre] the semantic model's declarations
 * (doc/PLAN-sema2.md): the base of every declared entity's class.
 */
#pragma once

#include "handle.h"
#include "frontend/cplusplus/parse.h"

namespace cplusplus::sema2
{

/* [basic.pre]/3: the kinds of entity the model declares so far */
enum class DeclarationKind : uint8_t {
    Function, /* [dcl.fct] */
};

class Declaration : public Handle
{
    SEMA2_HANDLE_OPTIONAL(Declaration)
  public:
    Declaration(const Storage &storage, uint32_t record)
        : Handle(storage, record)
    {
    }
    DeclarationKind kind() const;
    /* [basic.pre]/5: the declaration's name, as its declarator-id is
       written */
    TokenIndex name() const;
    /* [basic.def]/2: the declaration is a definition */
    bool is_definition() const;
};

} // namespace cplusplus::sema2
