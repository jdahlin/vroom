/* uses of the header's names: template-ids, a typedef, a base, a
   qualifier, a macro (expanded: not editable), a plain class */
#include "array.h"
#define ARRAY_OF(T) owned_array<T>
using ints = owned_array<int>;
struct table : owned_array<long> {
};
namespace space
{
struct inner {
    inner();
    ~inner();
};
} // namespace space
space::inner::inner()
{
}
space::inner::~inner()
{
}
int sum(owned_array<int> &a, ints &b, ARRAY_OF(char) &c)
{
    owned_array<int> local;
    index_type i = index_type(3).next();
    return static_cast<int>(local.count + i.value) + a.count + b.count +
           c.count;
}
