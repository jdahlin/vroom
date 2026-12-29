// Some of this should fail in MSVC, but work in clang
// when -fms-compatibility is enabled.
// RUN: %clang_cc1 -fsyntax-only -fms-compatibility -std=c++20 %s
// RUN: %clang_cc1 -fsyntax-only -fms-compatibility -std=c++20 -fexperimental-new-constant-interpreter %s

typedef long LONG;
typedef __int64 LONG_PTR, *PLONG_PTR;

#define FIELD_OFFSET(type, field) ((LONG_PTR)&(((type *)0)->field))

struct S {
  int x;
  int y;
};

constexpr bool cb_eq  = FIELD_OFFSET(S, y) == 4; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr bool cb_ne  = FIELD_OFFSET(S, y) != 0; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr bool cb_lt  = FIELD_OFFSET(S, y) < 8; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr bool cb_le  = FIELD_OFFSET(S, y) <= 4; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr bool cb_gt  = FIELD_OFFSET(S, y) > 0; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr bool cb_ge  = FIELD_OFFSET(S, y) >= 4; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr bool cb_bool = FIELD_OFFSET(S, y); /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */

static_assert(FIELD_OFFSET(S, y) == 4); /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
static_assert(FIELD_OFFSET(S, y) != 0); /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
static_assert(FIELD_OFFSET(S, y) < 8); /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
static_assert(FIELD_OFFSET(S, y) <= 4); /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
static_assert(FIELD_OFFSET(S, y) > 0); /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
static_assert(FIELD_OFFSET(S, y) >= 4); /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
static_assert(FIELD_OFFSET(S, y)); /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */


enum E {
  enum_offset_y = FIELD_OFFSET(S, y),
  enum_cmp_y    = FIELD_OFFSET(S, y) == 4
};

int arr_bound[FIELD_OFFSET(S, y)];
int arr_bound_cmp[FIELD_OFFSET(S, y) == 4 ? 1 : -1];

struct BitField {
  int bf1 : FIELD_OFFSET(S, y);
  int bf2 : FIELD_OFFSET(S, y) == 4;
};

template<int N>
struct TplInt {};

template<bool B>
struct TplBool {};

TplInt<FIELD_OFFSET(S, y)> tpl_int; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
TplBool<FIELD_OFFSET(S, y) == 4> tpl_bool; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */

void f() noexcept(FIELD_OFFSET(S, y) == 4) {} /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */

template<class T>
void g() {
  if constexpr (FIELD_OFFSET(S, y) == 4) { /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
  } else {
  }
}

struct ExplicitCtor {
  explicit(FIELD_OFFSET(S, y) == 4) ExplicitCtor(int) {} /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
};

alignas(FIELD_OFFSET(S,y)) int __g; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */

constinit int constinit_offset = FIELD_OFFSET(S, y); /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constinit bool constinit_bool = FIELD_OFFSET(S, y) == 4; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */

constexpr int constexpr_offset = FIELD_OFFSET(S, y); /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr int constexpr_cmp_as_int = FIELD_OFFSET(S, y) == 4; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr bool constexpr_bool = FIELD_OFFSET(S, y) == 4; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */

int switch_test(int v) {
  switch (v) {
  case FIELD_OFFSET(S, y): /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
    return 1;
  case FIELD_OFFSET(S, x): /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
    return 2;
  default:
    return 0;
  }
}

template<int N = FIELD_OFFSET(S, y)> /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
struct DefaultTplInt {};

template<bool B = FIELD_OFFSET(S, y) == 4> /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
struct DefaultTplBool {};

DefaultTplInt<> default_tpl_int; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
DefaultTplBool<> default_tpl_bool; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */

struct ArrayMember {
  int a[FIELD_OFFSET(S, y)];
};

union U {
  char c;
  int a[FIELD_OFFSET(S, y)];
};

typedef char typedef_arr[FIELD_OFFSET(S, y)];
using using_arr = char[FIELD_OFFSET(S, y)];

constexpr int ternary_offset = /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
    FIELD_OFFSET(S, y) == 4 ? FIELD_OFFSET(S, y) : -1;

constexpr bool logical_and = /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
    FIELD_OFFSET(S, y) == 4 && FIELD_OFFSET(S, x) == 0;

constexpr bool logical_or = /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
    FIELD_OFFSET(S, y) == 4 || FIELD_OFFSET(S, x) == 123;

constexpr bool logical_not = /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
    !FIELD_OFFSET(S, x);

constexpr int arithmetic_add = FIELD_OFFSET(S, y) + 1; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr int arithmetic_sub = FIELD_OFFSET(S, y) - 1; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr int arithmetic_mul = FIELD_OFFSET(S, y) * 2; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr int arithmetic_div = FIELD_OFFSET(S, y) / 2; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr int arithmetic_mod = FIELD_OFFSET(S, y) % 3; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */

constexpr int bit_or  = FIELD_OFFSET(S, y) | 1; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr int bit_and = FIELD_OFFSET(S, y) & 7; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr int bit_xor = FIELD_OFFSET(S, y) ^ 1; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr int bit_shl = FIELD_OFFSET(S, y) << 1; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr int bit_shr = FIELD_OFFSET(S, y) >> 1; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */

constexpr int comma_expr = (0, FIELD_OFFSET(S, y)); /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */

constexpr int cast_int = (int)FIELD_OFFSET(S, y); /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr long cast_long = (long)FIELD_OFFSET(S, y); /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
constexpr bool cast_bool = (bool)FIELD_OFFSET(S, y); /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */

template<class T, int N>
struct DependentTpl {};

DependentTpl<S, FIELD_OFFSET(S, y)> dependent_tpl; /*% differs why=the test is newer than clang 23: an offset taken through a null pointer is a constant with -fms-compatibility */
