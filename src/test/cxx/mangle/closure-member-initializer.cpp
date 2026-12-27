/* [abi:closure-types] a closure type in the initializer of a data member or
   an inline variable, as a template argument: a <nested-name> of the member's
   scope and its <data-member-prefix>.  Without the scope, two classes with a
   member of one name gave one symbol (OpenTTD's redraw_interval); an inline
   variable's or static member's $_N gave one in two translation units
   [impl.clang] */
template <class T> void use(T) {}
template <class F> struct Timer {
    template <class G> Timer(int, G g) { use(g); }
};
struct First {
    int n;
    Timer<int> timer = {3, [this](auto) { return n; }};
};
struct Second {
    int n;
    Timer<int> timer = {3, [this](auto) { return n + 1; }};
    Timer<int> two = {(use([](int) { return 1; }), 3), [](int) { return 2; }};
};
namespace Space {
struct Outer {
    struct Inner {
        Timer<int> timer = {3, [](auto) { return 1; }};
    };
    static inline Timer<int> shared = {1, [](auto) { return 1; }};
    static constexpr auto constant = [](auto a) { return a; };
};
inline Timer<int> variable = {3, [](auto) { return 1; }};
template <class T> inline Timer<T> generic = {3, [](auto) { return 1; }};
}
template <class T> struct Template {
    T n;
    Timer<int> timer = {3, [this](auto) { return n; }};
    static inline Timer<int> shared = {1, [](auto) { return 1; }};
};
int test()
{
    First first{};
    Second second{};
    Space::Outer::Inner inner{};
    Template<int> of_int{};
    Template<long> of_long{};
    (void)Space::generic<int>;
    (void)Template<int>::shared;
    use(Space::Outer::constant);
    return first.n + second.n + of_int.n + static_cast<int>(of_long.n) +
           Space::Outer::constant(1);
}
// MANGLE: _Z3useIN5First5timerMUlT_E_EEvS2_
// MANGLE: _Z3useIN5Space5Outer5Inner5timerMUlT_E_EEvS4_
// MANGLE: _Z3useIN5Space5Outer6sharedMUlT_E_EEvS3_
// MANGLE: _Z3useIN5Space5Outer8constantMUlT_E_EEvS3_
// MANGLE: _Z3useIN5Space7genericIiEMUlT_E_EEvS3_
// MANGLE: _Z3useIN5Space8variableMUlT_E_EEvS2_
// MANGLE: _Z3useIN6Second3twoMUliE0_EEvT_
// MANGLE: _Z3useIN6Second3twoMUliE_EEvT_
// MANGLE: _Z3useIN6Second5timerMUlT_E_EEvS2_
// MANGLE: _Z3useIN8TemplateIiE5timerMUlT_E_EEvS3_
// MANGLE: _Z3useIN8TemplateIiE6sharedMUlT_E_EEvS3_
// MANGLE: _Z3useIN8TemplateIlE5timerMUlT_E_EEvS3_
// MANGLE: _ZNK5Space5Outer8constantMUlT_E_clIiEEDaS2_
