// [temp.arg.template]/3: `>>` closing a nested and the enclosing template-argument-list
// does not add an argument to the template template-parameter's use.
template <class N, class A, template <class, class> class M>
struct H : M<N, H<N, A, M>> {
};
template <class N, class Self>
struct Set {
    int v = 3;
};
int main()
{
    H<int, int, Set> h;
    return h.v - 3;
}
