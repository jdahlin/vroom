/* cxx-run-requires: os!=windows */
/* (clang has no __float128 on x86_64-pc-windows-msvc) */
/* [ext:clang_type_traits] the unary type traits of __float128, each value
   clang's (llvm-libc's is_class_v<float128> in V8's ieee754.cc); x86-64
   only: clang has no __float128 on aarch64 */
#if defined(__x86_64__)
constexpr bool v_is_class = __is_class(__float128);
constexpr bool v_is_floating_point = __is_floating_point(__float128);
constexpr bool v_is_arithmetic = __is_arithmetic(__float128);
constexpr bool v_is_fundamental = __is_fundamental(__float128);
constexpr bool v_is_scalar = __is_scalar(__float128);
constexpr bool v_is_integral = __is_integral(__float128);
constexpr bool v_is_trivial = __is_trivial(__float128);
constexpr bool v_is_trivially_copyable = __is_trivially_copyable(__float128);
constexpr bool v_is_signed = __is_signed(__float128);
constexpr bool v_is_unsigned = __is_unsigned(__float128);
constexpr bool v_is_object = __is_object(__float128);
constexpr bool v_is_pod = __is_pod(__float128);
constexpr bool v_is_standard_layout = __is_standard_layout(__float128);
constexpr bool v_is_empty = __is_empty(__float128);
constexpr bool v_is_enum = __is_enum(__float128);
constexpr bool v_is_union = __is_union(__float128);
constexpr bool v_is_compound = __is_compound(__float128);
constexpr bool v_is_member_pointer = __is_member_pointer(__float128);
constexpr bool v_is_pointer = __is_pointer(__float128);
constexpr bool v_is_literal_type = __is_literal_type(__float128);
constexpr bool v_is_trivially_destructible = __is_trivially_destructible(__float128);
constexpr bool v_is_void = __is_void(__float128);
constexpr bool v_is_array = __is_array(__float128);
constexpr bool v_is_function = __is_function(__float128);
static_assert(v_is_class == false);
static_assert(v_is_floating_point == true);
static_assert(v_is_arithmetic == true);
static_assert(v_is_fundamental == true);
static_assert(v_is_scalar == true);
static_assert(v_is_integral == false);
static_assert(v_is_trivial == true);
static_assert(v_is_trivially_copyable == true);
static_assert(v_is_signed == true);
static_assert(v_is_unsigned == false);
static_assert(v_is_object == true);
static_assert(v_is_pod == true);
static_assert(v_is_standard_layout == true);
static_assert(v_is_empty == false);
static_assert(v_is_enum == false);
static_assert(v_is_union == false);
static_assert(v_is_compound == false);
static_assert(v_is_member_pointer == false);
static_assert(v_is_pointer == false);
static_assert(v_is_literal_type == true);
static_assert(v_is_trivially_destructible == true);
static_assert(v_is_void == false);
static_assert(v_is_array == false);
static_assert(v_is_function == false);
#endif
int main() { return 0; }
