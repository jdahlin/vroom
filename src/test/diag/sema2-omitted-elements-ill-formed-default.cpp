/* diag-vxx-flags: -ferror-limit=0 -std=c++20 */
/* [dcl.constexpr]/10, [dcl.constinit]/2 ([impl.clang]): an ill-formed default
   argument or default member initializer is reported where it is written, and
   again for a constexpr or constinit variable only where an array's omitted
   elements or an implicit constructor use it */
struct Y {
    int n;
    constexpr Y(int k = nope) : n(k) {}
};
struct Member { Y y; };
struct Base : Y {};
struct Array { Y a[2]; };
struct Initialized { int n = nope; };

/* the variable's own initializer names it: once */
constexpr Y one;
constexpr Y empty = {};
constexpr Y array[2];
constexpr Y every[2] = {{}, {}};
constexpr Member member_of_list = {};
const Y not_constexpr[2] = {};

/* the omitted elements */
constexpr Y omitted[2] = {};
constexpr Y direct[2]{};
constexpr Y some[2] = {Y(1)};
constexpr Y nested[2][2] = {};
constexpr Array in_class = {};
constinit Y constant[2] = {};
constexpr Initialized member_initializer[2] = {};

/* an implicit constructor's, each time */
constexpr Member member;
constexpr Member member_again;
constexpr Base base;
constexpr Array array_member;

void local()
{
    constexpr Y l[2] = {};
    static constexpr Y s[2] = {};
}

/* an instance's too; of one that does not depend on T, once */
template <class T> void instance()
{
    constexpr T dependent[2] = {};
    constexpr T one = {};
}
template void instance<Y>();
template <class T> void constinit_instance()
{
    static constinit T constant[2] = {};
}
template void constinit_instance<Y>();
template <class T> constexpr T variable_template[2] = {};
const Y *used = variable_template<Y>;
template <class T> struct Holder {
    static constexpr T member[2] = {};
};
const Y *held = Holder<Y>::member;

/* a parameter with such a default, given an argument: no constant expression
   names it */
struct Named {
    int n;
    constexpr Named(int k = nope) : n(k) {}
    constexpr Named(char, int k = nope) : n(1) {}
    constexpr int get(int k = nope) const { return k; }
    constexpr int unnamed(int k = nope) const { return n; }
};
constexpr Named given(1);
constexpr Named not_named('a', 1);
constexpr int got = not_named.get(1);
constexpr int kept = not_named.unnamed(1);
Named dynamic(1);
constexpr Y some_given[2] = {Y(1), Y(2)};
