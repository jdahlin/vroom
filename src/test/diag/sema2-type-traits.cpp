/* diag-vxx-flags: -ferror-limit=0 -std=c++20  */
/* sema2: [ext:clang_type_traits] as clang diagnoses them: an incomplete
   class, the number of arguments, and a failed static_assert of a trait
   (printed with its canonical types; parentheses as written) */
struct Incomplete;
using I = int;
typedef const int CI;
constexpr bool B = false;
constexpr int N = 2;
static_assert(__is_same(I, int));
static_assert(__is_same(CI, const int));
static_assert(!__is_same(CI, int));
static_assert(__is_same(int, long));
static_assert(__is_same(I, long));
static_assert(__is_same(const   int  *,int[3]));
static_assert(__is_trivial(Incomplete));
static_assert(__is_trivial(Incomplete[2]));
static_assert(__is_class(Incomplete));
static_assert(__is_aggregate(Incomplete));
static_assert(__is_pod(Incomplete[]));
static_assert(__is_void(int, int));
static_assert(__is_same(int));
static_assert(__is_void(int));
static_assert(__is_void(int) == 1);
static_assert(!__is_integral(int));
static_assert(__array_rank(int[2]) == 3);
static_assert(B == true);
static_assert(B == 1);
static_assert(N == true);
static_assert((N > 3) == 1);
static_assert((N) == 3);
static_assert(((N + 1)) * 2 == 3);
static_assert(((N == 3)));
static_assert(((N)) == 3);
static_assert((false));
/* each trait's completeness: an array's element for most class
   properties, but none for an unbounded array's destructibility, and
   the type itself for empty, aggregate, polymorphic, abstract, final */
struct Later;
bool trivial_elements = __is_trivial(Later[2]);
bool destructible_elements = __is_destructible(Later[2]);
bool empty_itself = __is_empty(const Later);
bool destructible_written = __is_destructible(const Later[2][3]);
bool pod_elements = __is_pod(const Later[2][3]);
