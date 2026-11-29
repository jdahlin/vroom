// [temp.param]/10: the default template-arguments of all declarations of a
// class template merge, those of a later non-defining redeclaration too
// (cppgc's BasicMember: declared bare, then with defaults)
template <class T, class Policy, class Size> class Member;

struct Strong {
    static const int tag = 7;
};
using DefaultPolicy = Strong;

template <class T, class Policy = DefaultPolicy, class Size = T>
class Member;

template <class T, class Policy, class Size> class Member
{
  public:
    int value() const
    {
        return Policy::tag * 100 + static_cast<int>(sizeof(Size));
    }
};

// the defaults over two redeclarations, no definition between
template <class A, class B, int N> struct Pair;
template <class A, class B, int N = 3> struct Pair;
template <class A, class B = A, int N> struct Pair;
template <class A, class B, int N> struct Pair {
    int value() const
    {
        return static_cast<int>(sizeof(B)) * 10 + N;
    }
};

int main()
{
    Member<char> a;
    Member<int, Strong, short> b;
    Pair<int> p;
    Pair<int, char> q;
    if (a.value() != 701)
        return 1;
    if (b.value() != 702)
        return 2;
    if (p.value() != 43 || q.value() != 13)
        return 3;
    return 0;
}
