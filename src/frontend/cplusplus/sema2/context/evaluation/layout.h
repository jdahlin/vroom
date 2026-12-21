/*
 * layout.h: how the evaluator lays out an object: one slot per scalar, a
 * class's base classes first ([class.base.init]/13), then its members; a
 * union's members each their own slots, those of inactive ones without a
 * value ([class.union]/2).
 */
#pragma once

#include "../context.h"

namespace cplusplus::sema2
{

/* the types of the objects whose values an EvaluationResult holds: a
   scalar, or a reference to one */
bool holds_value(Type type);
/* the slots of an object of `type`; none of one not laid out (a virtual
   function, a bit-field, a reference member, too many) */
Optional<uint32_t> slot_count(Type type);
Optional<uint32_t> class_slot_count(Class c);
/* where `member`, its class's or a base's, is among `c`'s slots */
Optional<uint32_t> member_slot(Class c, Declaration member);
/* where the base `base` (direct or not) begins */
Optional<uint32_t> base_slot(Class c, Class base);

} // namespace cplusplus::sema2
