/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:gnu_attributes]: attributes an error of the program depends on, once
   taken as hints: no_specializations ([impl.clang]:
   -Winvalid-specialization, an error by default) and tls_model */
template <class T> struct [[clang::no_specializations("use Trait2")]] Trait {
};
template <> struct Trait<int> {};
template <class T> struct Trait<T *> {};
template struct Trait<char>;

template <class T> struct [[clang::no_specializations]] Declared;
template <> struct Declared<int> {};
/* (clang: a class template's last declaration, a function template's
   first) */
template <class T> struct [[clang::no_specializations]] Later;
template <class T> struct Later {};
template <> struct Later<int> {};

template <class T> [[clang::no_specializations]] void function(T) {}
template <> void function<int>(int) {}
template <class T> void later(T);
template <class T> [[clang::no_specializations]] void later(T) {}
template <> void later<int>(int) {}

__attribute__((tls_model("fast"))) static thread_local int model;
__attribute__((tls_model("local-exec"))) static int not_thread_local;

/* [dcl.align]/6, and a partial specialization's attributes after it */
template <unsigned N> struct alignas(N * 2) Unaligned;
template <unsigned N> struct Unaligned {};
template <unsigned N> struct alignas(8) Realigned;
template <unsigned N> struct alignas(16) Realigned {};
template <class T> struct Packed {};
template <class T> struct Packed<T *> {
    char c;
    int i;
} __attribute__((packed));
static_assert(sizeof(Packed<int *>) == 5);
