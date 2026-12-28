export module linked;
export extern "C++" { namespace n {
struct Held { template <class T> int f(T t); int g(); };
int friends_first();
int friends_last();
int imported();
int names();
int locals();
} }
/* the module's own: only the importer uses it */
export inline int attached(int x) { struct I { int g(int y) { return y ? y : attached(y + 1); } }; return I().g(x); }
