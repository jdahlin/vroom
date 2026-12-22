/* cxx-run-flags: -std=c++20 -fsema2 */
// [basic.link]/3.1, [dcl.stc]: templates declared static or extern: a specialization of a
// static one has internal linkage
template <class T> static int f(T x) { return x+1; }
template <class T> static T zero();
template <class T> static T zero() { return T(); }
template <class T> extern int size_class(const void *);
template <class T> extern int size_class(const void *) { return sizeof(T); }
template <> int f<char>(char) { return 7; }
template <class T> static int sv = 3;
template <class T> extern int ev;
template <class T> int ev = 4;
template <class T> extern const int cv;
template <class T> const int cv = 4;
struct S { template <class T> static int g(T t); };
template <class T> int S::g(T t) { return f(t) + sv<T> + ev<T> + cv<T>; }
template <class T> T loc() { static T x = 3; return ++x; }
template <class T> static T lo() { static T x = 3; return ++x; }
static int k(long) { return 2; }
template <class T> int usesk(T t) { return k(t); }
int main() { return f(1) + zero<int>() + size_class<int>(nullptr) + f('c') + S::g(3) - 2 - 4 - 7 - 15 +loc<int>()+lo<int>()-8 + usesk(2)-2; }
