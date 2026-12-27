// -O1: a store into one object leaves what was loaded from another one, whatever the index into
// either: two globals, and an array of the function's own and a global (Stanford/Oscar's Fft and
// Exptab, all floats, so that their type tells nothing).  Through a pointer the store may write it.
// ROW: none
// LEVEL: -O1
// STAGE: redundant-extensions
// COUNT: globals: load\.4 v: 1
// COUNT: pointer: load\.4 v: 2
static float from[64], to[64];
float globals(int i, int j)
{
    float a = from[i];

    to[j] = a + 1;
    return a * from[i];
}
float pointer(float *p, int i, int j)
{
    float a = from[i];

    p[j] = a + 1;
    return a * from[i];
}
float *addresses(int i)
{
    if (i)
        return from;
    return to;
}
