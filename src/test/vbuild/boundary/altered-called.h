#ifndef ALTERED_CALLED_H
#define ALTERED_CALLED_H
// used and defined where they are declared
int weak_called();
inline int calls_weak()
{
    return weak_called();
}
#endif
