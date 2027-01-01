//% flags -std=c++20 -fno-rtti
// What needs the type_info objects that -fno-rtti leaves out is an error.
namespace std { class type_info { public: const char *name() const; }; }
struct A { virtual ~A(); };
struct B : A {};
void *most_derived(A *a) { return dynamic_cast<void *>(a); }
A *up(B *b) { return dynamic_cast<A *>(b); }
B *down(A *a) { return dynamic_cast<B *>(a); }
B &down(A &a) { return dynamic_cast<B &>(a); }
const char *of_type() { return typeid(int).name(); }
const char *of_object(A &a) { return typeid(a).name(); }
template <class T> T dependent(A *a) { return dynamic_cast<T>(a); }
B *instantiated(A *a) { return dependent<B *>(a); }
