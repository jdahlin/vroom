/* pass-order.h: the order in which the code generator runs the passes on VIR, for a test that runs them in it too */
#ifndef VCC_PASS_ORDER_H
#define VCC_PASS_ORDER_H

#include "common/vector.h"

namespace vir
{
struct PassInfo;
} // namespace vir

namespace codegen
{

/* appends the VIR pass of each row of the builder's table that has one (codegen/vir/pass-table.cpp), in the table's
   order: those of every level and target, and a pass as often as it has rows */
void vir_passes_in_order(common::vector<const vir::PassInfo *> *order);

} // namespace codegen

#endif
