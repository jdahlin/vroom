// What a lookup finds here, altered-hides.h hides from it
#ifndef ALTERED_BEYOND_H
#define ALTERED_BEYOND_H
enum class Flag { One };
int operator-(Flag, Flag);
template <class T> int operator+(T, char)
{
    return 1;
}
#endif
