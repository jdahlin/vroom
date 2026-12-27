#ifndef ALTERED_BEYOND_TEMPLATE_H
#define ALTERED_BEYOND_TEMPLATE_H
#include "altered-beyond.h"
namespace around
{
struct Sum {
    operator long() const
    {
        return 7;
    }
};
template <class T> long add_any(T c)
{
    return c + 'a';
}
} // namespace around
#endif
