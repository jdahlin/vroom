/*
 * lifetimes.h: whether the lifetimes that are named are declared, and those
 * that are left out may be (lifetimes.cpp).
 */
#ifndef VCC_FRONTEND_RUST_LIFETIMES_H
#define VCC_FRONTEND_RUST_LIFETIMES_H

#include "flow.h"

namespace rust
{

/* in the crate's items */
void check_lifetimes(Program &program);
/* in a body, of whose expressions these are all */
void check_lifetimes(Program &program, const FlowBody &body,
                     const OwnedArray<Expression *> &expressions);

} // namespace rust

#endif
