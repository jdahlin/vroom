// [temp.res]/10, [temp.dep.candidate]/1: a non-dependent call in a template
// binds at the template's definition: a function declared after it in the
// namespace is not found; [basic.lookup.unqual]/1: an inner declaration hides
// the outer; [basic.lookup.qual]: ::name starts at the global namespace.
int pick(char) { return 1; }
namespace inner {
int pick(char) { return 10; }
template <class T> int call() { return pick('a'); }
int pick(int) { return 11; }
int outer_pick() { return ::pick('a'); }
}
template <class T> int call() { return pick('a'); }
int pick(int) { return 2; }

int shadow = 5;
int use_shadow()
{
    int shadow = 6;
    return shadow;
}

int main()
{
    if (call<int>() != 1)
        return 1;
    if (inner::call<int>() != 10)
        return 2;
    if (inner::outer_pick() != 1)
        return 3;
    if (use_shadow() != 6 || ::shadow != 5)
        return 4;
    return 0;
}
