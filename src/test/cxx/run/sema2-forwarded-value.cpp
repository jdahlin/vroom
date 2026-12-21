/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.alias]/2: a value-dependent argument forwarded through an alias
   template */
template<class T, T v> struct Constant { static int of() { return int(v); } };
template<bool B> using Bool = Constant<bool, B>;
template<bool N> struct Holder { Bool<N> b; };
int main() {
    Holder<true> h;
    Holder<false> z;
    return h.b.of() == 1 && z.b.of() == 0 ? 0 : 1;
}
