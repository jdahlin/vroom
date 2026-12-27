/* diag-vxx-flags: -std=c++20 -fsema2 */
/* A friend declared in a class is no member of it: its trailing requires-clause
   has no 'this', also when its name is qualified. */
namespace N { template <class T> void known(T); struct M { template <class T> void in(T); }; }
struct A { template <class T> friend void N::unknown(T); };
struct B { template <class T> friend void N::known(T, int); };
struct C { template <class T> friend void N::M::out(T); };
struct D { int x; template <class T> friend void N::known(T) requires(sizeof(this->x) > 1); };
struct E { int x; template <class T> friend void hid(T) requires(sizeof(this->x) > 1); };
