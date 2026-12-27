// missed: ... and uses it: the template calls the unit's function
#include "leaning-finds-by.h"
namespace finds
{
int number(const Key &key)
{
    return key.value;
}
} // namespace finds
int own = finds::kept(finds::Key{3});
