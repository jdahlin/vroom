/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.explicit]: a member class instantiated twice or outside its
   template's namespace; a variable of another type than the
   specialization's */
template <class T> struct A {
    struct N {};
    struct M {};
};
template struct A<int>::N;
template struct A<int>::N;
namespace q {
template struct A<int>::M;
}
template <class T> constexpr int w = 1;
template int w<int>;
