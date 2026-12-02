/* [namespace.qual], [over.call]: N::operator<<(args) called by its qualified
   operator-function-id over operator functions and operator templates of
   the namespace, also in decltype (abseil's
   detect_specialization::operator<< in check_op.h) */
struct OS {};
template <class T> T &&dv();
namespace ds {
long op(OS &, int);
double op(OS &, double);
template <class Tr> char op(Tr &, char);
}
namespace ds2 {
long operator<<(OS &, int);
double operator<<(OS &, double);
template <class Tr> char operator<<(Tr &, char);
}
template <class T> decltype(ds::op(dv<OS &>(), dv<const T &>())) det(char);
template <class T> decltype(ds2::operator<<(dv<OS &>(), dv<const T &>())) det2(char);
static_assert(sizeof(decltype(det<int>(0))) == sizeof(long));
static_assert(sizeof(decltype(det2<int>(0))) == sizeof(long));
static_assert(sizeof(decltype(det2<char>(0))) == 1);
namespace ds2 {
long operator<<(OS &, int v) { return v + 1; }
template <class Tr> char operator<<(Tr &, char c) { return c; }
}
int main()
{
    OS os;
    if (ds2::operator<<(os, 4) != 5)
        return 1;
    if (ds2::operator<<(os, 'a') != 'a')
        return 2;
    return 0;
}
