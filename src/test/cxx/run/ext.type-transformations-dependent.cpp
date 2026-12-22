/* [ext:clang_type_traits]: transformations of a dependent type, substituted
   and mangled, and of arrays, references and enumerations */
template <class T> using rc = __remove_cvref(T);
template <class T> rc<T> copy(T &&t) { return t; }
template <class T> __make_unsigned(T) up(T t) { return t; }
template <class T> __underlying_type(T) under(T t) { return static_cast<__underlying_type(T)>(t); }
enum class E : short { a = 5 };
static_assert(__is_same(__remove_const(const int[3]), int[3]));
static_assert(__is_same(__remove_all_extents(const int[3][4]), const int));
static_assert(__is_same(__decay(int(&)[3]), int *));
static_assert(__is_same(__make_signed(const char32_t), const int));
static_assert(sizeof(__make_signed(wchar_t)) == sizeof(wchar_t) && __is_signed(__make_signed(wchar_t)));
static_assert(__is_same(__add_lvalue_reference(int &&), int &));
static_assert(__is_same(__add_pointer(int &), int *));
static_assert(__is_same(__remove_pointer(int *const), int));
int main() { int i = 3; return copy(i) - 3 + (up(-1) != 0xffffffffu) + (under(E::a) - 5); }
