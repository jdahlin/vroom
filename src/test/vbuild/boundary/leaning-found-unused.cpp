// shared: it declares what a template would have called that only a file it
// does not include uses
#include "leaning-finds.h"
namespace finds
{
int number(const Key &key)
{
    return key.value;
}
} // namespace finds
int own = finds::number(finds::Key{3});
