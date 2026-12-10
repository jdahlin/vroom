/* diag-flags: -std=c++98 */
/* diag-differs: clang gives each template's reason */
template <class T> void f(T *);
void g()
{
    f(0);
}
