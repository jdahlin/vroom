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
