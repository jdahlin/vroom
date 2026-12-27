// [temp.constr.decl]/3.3: a constructor declared only in a class template,
// with a requires-clause the specialization does not satisfy: still
// declared (no default constructor is implicitly declared), never viable
// ([over.match.viable]/3), so default-initialization takes the one with a
// default argument; a satisfied one declared only is an ordinary
// declaration (its copy constructor here is never odr-used).
#include <stdio.h>

template <class T> struct Holder {
    int which;
    Holder() requires(sizeof(T) == 1);
    Holder(int w = 7) : which(w) {}
    Holder(const Holder &) requires(sizeof(T) > 100);
    Holder(const Holder &other) requires(sizeof(T) <= 100)
        : which(other.which + 1)
    {
    }
};

int main()
{
    Holder<int> h;
    Holder<int> copy = h;
    printf("%d %d\n", h.which, copy.which);
    return 0;
}
