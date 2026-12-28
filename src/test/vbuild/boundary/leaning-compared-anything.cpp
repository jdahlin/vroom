// missed: a conversion function template makes any class of what is subtracted
#include "leaning-compares-any.h"
namespace converts
{
struct Day {
    int value;
};
inline int operator-(const Everything &, const Day &)
{
    return 2;
}
} // namespace converts
int own = converts::kept(converts::Everything{}, converts::Everything{});
