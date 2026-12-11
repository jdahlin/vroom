/* cxx-run-flags: -std=c++14 */
/* [ext:gnu_attributes] weak_import leaves a definition strong;
   [temp.class.spec.match]/2: a variable partial specialization of pointer
   type, defined by a qualified name, is the one used */
extern "C" int printf(const char *, ...);
__attribute__((weak_import)) int f() { return 1; }
__attribute__((weak_import)) int absent();
int anchor = 7;
namespace N {
template <class T> int *v = 0;
}
template <class T> int *N::v<T *> = &anchor;
int main() {
    if (absent)
        printf("%d\n", absent());
    int *p = N::v<int *>;
    printf("%d %d\n", f(), p ? *p : -1);
    return 0;
}
