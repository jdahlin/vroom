export module linked;
export extern "C++" { namespace n {
struct Held { template <class T> int f(T t); int g(); };
int friends_first();
int friends_last();
int imported();
int names();
} }
