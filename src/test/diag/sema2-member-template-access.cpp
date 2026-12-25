/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.access]/1, /4: a member template and a static member function chosen
   by a qualified name have their access; [temp.mem]/2, [over.load]/2.2 */
class Access {
    static int plain(int) { return 0; }
    template <class T> static int priv(T) { return 1; }
    template <class T> int object(T) { return 2; }
};
int a = Access::plain(1);
int b = Access::priv(1);
int c = Access::priv<int>(1);
int d(Access access) { return access.object(1); }

struct D {
    template <class T> ~D();
};
struct Overload {
    template <class T> static int f(T);
    template <class T> int f(T) const;
};
