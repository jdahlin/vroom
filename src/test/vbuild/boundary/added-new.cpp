// shared: operator new and delete, which every unit has, declared by a
// header it does not include
#include "added-a.h"
struct Owned {
    int *value = new int(a::twice(2));
    ~Owned() { delete value; }
};
int owned()
{
    return *Owned().value;
}
