/* cxx-run-flags: -std=c++20 */
/* a noescape parameter of a member of a class that a declarator instantiates is
   not the declarator's own (WebKit's OrderedHashMap) */
template <class T> struct Visitor {
    static constexpr int size = 2;
    int each([[clang::noescape]] int (*visit)(T)) { return visit(20); }
};
using Row = int (*)(int (&)[Visitor<int>::size]);
int sum(int (&row)[2]) { return row[0] + row[1]; }

int main()
{
    int row[Visitor<char>::size] = {1, 2};
    Row f = sum;
    if (f(row) != 3)
        return 1;
    return Visitor<int>().each([](int x) { return x * 2; }) - 40;
}
