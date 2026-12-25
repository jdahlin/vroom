#define UNIT 20
#include "shared.h"

int member_in_callee() { return Holder::member<Local>.value; }
int variable_in_callee() { return variable<Local>.value; }
int guarded_in_callee() { return guarded(); }
int count_in_callee() { return count<&run<Adder>>(); }
int own_in_callee() { return own<int>; }
int own_closure_in_callee() { return own_closure<int>(0); }
int own_function_in_callee() { return own_function<int>(0); }
int partial_in_callee() { return partial<int *>; }
int named_in_callee() { return named(adder()).value; }
int partial_closure_in_callee() { return partial_closure<int *>(0); }
int read_in_callee() { return read(Iterator<OfUnit>()); }
int counted_in_callee() { return counted(Iterator<OfUnit>()); }
int closures_in_callee() { return closures(); }
const void *kind_in_callee() { return address_of(typeid(decltype(kind()) *)); }
int shared_closure_in_callee() { return applied(SharedClosure::shared); }

/* not inline: each unit has one, of its own type */
void takes_closure(decltype(partial_closure<int *>) *) {}
bool equal(Iterator<OfUnit>, Iterator<OfUnit>) { return true; }
int argument_closure_in_callee() { return argument_closure(); }
