/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.arg.explicit]/8, [temp.dep.candidate]: a template found where the call is written does not take the arguments;
// which others there are is known when the call's own are
namespace M {
struct S {
    int a = 3;
};
template <class T> int get(const S &s) { return s.a + sizeof(T); }
} // namespace M
template <int I> int get(int i) { return i + I; }
template <class T> int typed(T t) { return get<char>(t); }
template <class T> int valued(T t) { return get<5>(t); }

int main()
{
    if (typed(M::S{}) != 4)
        return 1;
    return valued(2) - 7;
}
