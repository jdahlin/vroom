/*
 * object-elements.h: the subobjects of a template parameter object
 * ([temp.param]/8), whose values are a pack's (Variable::parameter_object()).
 */
#pragma once

#include "../context/context.h"

namespace cplusplus::sema2
{

/* a subobject: its values begin at `first` of the pack */
struct ObjectElement {
    Type type;
    uint32_t first = 0;
    bool zero = false;
    /* a base class subobject */
    bool base = false;
    /* a union's active member */
    Optional<Name> designated;
};

/* the subobjects of the object of `type` whose values begin at `next`,
   which is moved past them */
class ObjectElements
{
  public:
    ObjectElements(Specialization values, OwnedArray<ObjectElement> &elements)
        : values(values), elements(elements)
    {
    }
    void walk(Type type, uint32_t &next);

  private:
    void element(Type type, uint32_t &next, Optional<Name> designated,
                 bool base = false);
    /* every value is zero, and a union's first member the active one */
    bool is_zero(Type type, uint32_t &next);
    Specialization values;
    OwnedArray<ObjectElement> &elements;
};

} // namespace cplusplus::sema2
