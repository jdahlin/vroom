#define UNIT 20
#define unnamed unnamed_in_callee
#include "shared.h"

int members_in_callee() { return members_of_unit(); }
const void *type_in_callee() { return address_of(typeid(&unnamed)); }
