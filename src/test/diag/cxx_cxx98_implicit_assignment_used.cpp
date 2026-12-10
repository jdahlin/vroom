/* [class.copy.assign]: before C++11 too, an assignment that needs an
   implicit copy assignment operator that cannot be defined is ill-formed */
/* diag-flags: -x c++ -std=c++98 */
/* diag-differs: clang reports it at the class, with a note at the assignment */
struct R {
    int &r;
    R(int &x) : r(x) {}
};
int i;
void f()
{
    R a(i), b(i);
    a = b;
}
