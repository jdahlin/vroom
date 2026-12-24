/* cxx-run-flags: -fsema2 */
/* [dcl.spec.auto]: deduced return types in recursive templates and in
   overload sets, decltype(auto) before a qualified name, and variable
   template specializations first named in unevaluated operands */
extern "C" int printf(const char *, ...);

template <typename T> auto one() { return 1; }
template <typename T> auto several() { return 2l; }
template <typename T> auto several(int) { return "bad"; }
template <typename T> struct Outer {
    static auto member() { return 3.5; }
    static auto member(int) { return "bad"; }
};
template <typename T> T call(T (*p)()) { return p(); }

struct Node {
    int value;
    Node *left;
};

/* the recursive call's arguments depend on nothing */
auto depth(auto node, int left)
{
    if (left == 0)
        return node;
    return depth(new Node{node->value + 1, nullptr}, left - 1);
}

namespace n
{
decltype(auto) qualified();
struct Friend {
    friend decltype(auto) ::n::qualified();

private:
    static int secret() { return 7; }
};
} // namespace n
decltype(auto) ::n::qualified() { return Friend::secret(); }

template <class T> constexpr int twice = sizeof(T) * 2;
template <class T> int counted = 40;
template <class T>
concept big = twice<T> > 4;
template <big T> int size_of(T) { return twice<T>; }
template <class T> int size_of(T) { return 0; }

int main()
{
    decltype(counted<int>) zero = 0;
    counted<int> += 2;
    printf("%d %ld %g\n", call(one<int>), call(several<int>),
           call(Outer<long>::member));
    printf("%d %d\n", depth(new Node{1, nullptr}, 3)->value, n::qualified());
    printf("%d %d %d\n", zero + counted<int>, size_of(1), size_of('c'));
    static_assert(sizeof(twice<char>) == 4 && twice<char> == 2);
    return 0;
}
