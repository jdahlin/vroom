/* [dcl.typedef]/2: an alias-declaration that is not a template's may define
   an enumeration (LLVM's TargetSubtargetInfo: using AntiDepBreakMode =
   enum { ANTIDEP_NONE, ANTIDEP_CRITICAL, ANTIDEP_ALL }) */
struct T {
    using Mode = enum { NONE, CRITICAL, ALL };
    Mode m = CRITICAL;
    Mode get() const { return m; }
};
using G = enum { GA = 3, GB };
int main()
{
    T t;
    T::Mode x = T::ALL;
    G g = GB;
    return t.get() == T::CRITICAL && x == 2 && g == 4 ? 0 : 1;
}
