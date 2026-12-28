// missed: in a class or an enumeration
enum Own {
    First,
#include "within-names.h"
    Second = WITHIN_NAME
};
int own_enumerators = Second;
