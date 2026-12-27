/* [basic.lookup.argdep]/2, CWG33: an argument that is a template-id has the associated entities of every
   template of its name, also of one that its arguments cannot select: v<int> is the template with a type
   parameter, and N is found through the one with a value parameter. */
namespace N {
struct Q {};
int called(void (*f)())
{
    f();
    return 1;
}
}
int runs;
template <int> N::Q v();
template <typename> void v() { runs++; }

namespace M {
struct Left {};
struct Right {
    friend int operator+(Left, Right (*f)())
    {
        f();
        return 2;
    }
};
template <typename T> Right right()
{
    runs += sizeof(T);
    return {};
}
}

int main()
{
    if (called(v<int>) != 1 || called(&v<int>) != 1 || runs != 2)
        return 1;
    if (M::Left() + M::right<char> != 2 || runs != 3)
        return 2;
    return 0;
}
