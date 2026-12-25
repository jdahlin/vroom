/* cxx-unsupported: dump */
/* [impl.clang] clang::noescape on a parameter is part of the function's type
   (U8noescape): refused in a function type written out, and where the type of
   a function declared with one is used */
void ordinary([[clang::noescape]] int *p);
void call(int *p) { ordinary(p); }
void parameter(void (*callback)([[clang::noescape]] int *));
void (*variable)([[clang::noescape]] int *);
typedef void Typedef([[clang::noescape]] int *);
template <class T> struct type {};
type<void([[clang::noescape]] int *)> argument;
decltype(&ordinary) address;
void (*pointer)(int *) = ordinary;
