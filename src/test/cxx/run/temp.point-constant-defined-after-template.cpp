/* cxx-run-flags: -std=c++20 */
// [temp.point], [expr.const]/5.8: a local variable of a template's instance is initialized at the point of instantiation, where a
// constant defined after the template is known
extern const int g;
template <class T> int function() {
    const T k = g;
    static_assert(k == 3);
    return k;
}
template <class T> struct A {
    int member() {
        const T k = g;
        static_assert(k == 3);
        return k;
    }
    int closure() {
        auto l = [](auto x) {
            const decltype(x) k = g;
            static_assert(k == 3);
            return k;
        };
        return l(T{});
    }
    int local() {
        struct L {
            int get() {
                const T k = g;
                static_assert(k == 3);
                return k;
            }
        };
        return L().get();
    }
};
const int g = 3;
int main() { return function<int>() + A<int>().member() + A<int>().closure() + A<int>().local() - 12; }
