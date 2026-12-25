// [temp.expl.spec]/15: the constrained member templates of a class template
// specialization, specialized with the constraints their declaration has
// ([temp.constr.decl]/4; clang 23 takes them for others).
template <class T> concept Small = sizeof(T) <= 4;
template <class T> struct Outer {
    template <Small U> static int variable;
    template <class U, bool V>
        requires V
    struct Member {
        char size[1];
    };
};
template <> template <Small U> int Outer<int>::variable = 7;
template <>
template <class U, bool V>
    requires V
struct Outer<int>::Member {
    char size[2];
};

int main()
{
    if (Outer<int>::variable<int> != 7)
        return 1;
    if (sizeof(Outer<int>::Member<int, true>) != 2 ||
        sizeof(Outer<char>::Member<int, true>) != 1)
        return 2;
    return 0;
}
