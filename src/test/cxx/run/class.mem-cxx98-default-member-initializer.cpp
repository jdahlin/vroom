/* cxx-run-flags: -std=c++98 */
// [class.mem]/9: a default member initializer, which clang accepts before
// C++11 as an extension; a constructor that does not name the member
// initializes it from it ([class.base.init]/9).
struct V {
    int n;
    int &r = n;
    int m = 7;
    V() : n(3) {}
    V(int k) : n(k), m(k * 2) {}
};

int main()
{
    V a;
    V b(5);
    a.r = 11;
    if (a.n != 11 || a.m != 7)
        return 1;
    if (b.n != 5 || b.m != 10 || &b.r != &b.n)
        return 2;
    return 0;
}
