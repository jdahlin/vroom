/* diag-vxx-flags: -std=c++20 -fsema2 */
/* what C++23 adds is refused in C++20, each by its LanguageFeature */
struct S {
    int v;
    int f(this const S &self);
    int operator[](int i) const;
};
int copy(int x)
{
    int y = auto(x);
    return auto{y};
}
auto recursive = [](this auto self, int n) { return n; };
int none(const S &s)
{
    return s[];
}
