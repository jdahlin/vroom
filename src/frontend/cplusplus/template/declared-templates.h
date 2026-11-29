/*
 * declared-templates.h: what the files of template declarations
 * (declared-templates.cpp and the files split from it by kind) share.
 */
#ifndef VCC_CPLUSPLUS_DECLARED_TEMPLATES_H
#define VCC_CPLUSPLUS_DECLARED_TEMPLATES_H

namespace cplusplus
{

/* [temp.mem.enum]/1: a member enumeration of a class template defined
   outside it (template<class T> enum A<T>::E : T {...};): the
   nested-name-specifier before the enum's name (name), whose last
   component is the simple-template-id A<T>, or 0 */
VPRIV SyntaxRef out_of_class_member_enum(SyntaxRef only,
                                         optional<token_index &> name);

/* whether a type is made of a template-parameter type, of one at position
   from or after if from is given (declared-templates.cpp) */
VPRIV bool
made_of_template_parameter(const types &table, qualified_type t,
                           optional<const entities &> parameters = {},
                           uint64_t from = 0);
/* [temp.mem.class]/1: the simple-template-id O<T> of a member class of a
   class template defined outside it, and optionally the member class
   name's token (declared-templates.cpp) */
VPRIV SyntaxRef out_of_class_class_member(SyntaxRef only,
                                          optional<token_index &> name = {},
                                          bool partial = false);

} // namespace cplusplus

#endif
