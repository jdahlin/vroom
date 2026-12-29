/*
 * structured-binding.h: [dcl.struct.bind] what the names of a structured
 * binding declaration are bound to.
 */
#pragma once

#include "declarations.h"

namespace cplusplus::sema2
{

class StructuredBindingRules
{
  public:
    explicit StructuredBindingRules(Context &context) : context(context)
    {
    }
    /* [dcl.struct.bind]/1: the bindings of `names` to `initial` of the
       declared type (`cv auto`, or a reference to it); `copies_elements`: the
       initializer has the form = E, which copy-initializes an array's */
    Checked bind(Location at, Type declared, Expression initial,
                 const VariableSpecifics &specifics,
                 const ScratchFrame<BoundName> &names,
                 bool copies_elements = false);
    Analysed<Optional<uint64_t>> binding_size(Location at, Type type);

  private:
    Variable unnamed_variable(Location at, Type type,
                              const VariableSpecifics &specifics);
    Analysed<Variable> array_binding_object(Location at, Type declared,
                                            Expression initial,
                                            const VariableSpecifics &specifics,
                                            bool copies_elements);
    Analysed<Expression> element_of(Expression array, uint32_t i);
    void declare_binding(BoundName name, Type type, Expression lvalue,
                         const VariableSpecifics &specifics);
    Checked as_many_names(Location at, Type type, uint64_t count,
                          const ScratchFrame<BoundName> &written,
                          ScratchFrame<BoundName> &each);
    Checked known_bindings(Location at, Type declared, Expression initial,
                           const ScratchFrame<BoundName> &names);
    Checked bind_elements(Variable e, const VariableSpecifics &specifics,
                          const ScratchFrame<BoundName> &names);
    static Optional<Class> class_of_members(Class c, Optional<Class> &other);
    Analysed<Optional<Class>> members_bound(Location at, Type type, Class c,
                                            ScratchFrame<DataMember> &members);
    Checked bind_members(Variable e, Class c,
                         const VariableSpecifics &specifics,
                         const ScratchFrame<BoundName> &names);
    Checked bind_tuple_element(Variable e, Type type,
                               const VariableSpecifics &specifics,
                               BoundName name, uint32_t i);
    Checked bind_tuple(Variable e, Type type,
                       const VariableSpecifics &specifics,
                       const ScratchFrame<BoundName> &names);
    Analysed<Optional<Declaration>>
    trait_member(Location at, const char *trait, const char *name,
                 CheckedSpan<const TemplateArgument> arguments);
    Analysed<Optional<uint64_t>> tuple_size(Location at, Type type);
    Analysed<Expression> tuple_get(Expression e, uint32_t i);
    Context &context;
};

} // namespace cplusplus::sema2
