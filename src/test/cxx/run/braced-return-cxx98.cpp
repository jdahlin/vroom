/* cxx-run-flags: -std=c++98 */
/* [ext.clang] a braced-init-list in a return statement before C++11 */
extern "C" int printf(const char *, ...);

struct P {
    int x, y;
};


P aggregate() { return {1, 2}; }
template <class T> T scalar(T t) { return {t}; }

int main()
{
    P p = aggregate();
    printf("%d %d %d\n", p.x, p.y, scalar(5));
    return 0;
}
