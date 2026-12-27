// missed: ... and that it uses itself, before and after
#include "leaning-finds.h"
int before = finds::number_of(finds::Key{3});
namespace finds
{
int number(const Key &key)
{
    return key.value;
}
} // namespace finds
int after = finds::number_of(finds::Key{3});
