/* diag-vxx-flags: -ferror-limit=0 -std=c++20  -fexceptions -fsyntax-only */
/* sema2: what [dcl.fct.def.coroutine], [expr.await], [expr.yield] and
   [stmt.return.coroutine] accept (namespaces ok_*) and refuse (bad_*) */
namespace std {
using size_t = decltype(sizeof 0);
template <class R, class... Args> struct coroutine_traits { using promise_type = typename R::promise_type; };
template <class P = void> struct coroutine_handle { static coroutine_handle from_address(void *) noexcept; void *address() const noexcept; };
template <> struct coroutine_handle<void> { template <class P> coroutine_handle(coroutine_handle<P>) noexcept; void *address() const noexcept; };
struct nothrow_t {}; extern const nothrow_t nothrow;
}
struct suspend { bool await_ready() noexcept; void await_suspend(std::coroutine_handle<>) noexcept; void await_resume() noexcept; };
struct valued { bool await_ready(); std::coroutine_handle<> await_suspend(std::coroutine_handle<>); int &await_resume(); };
struct task { struct promise_type { task get_return_object(); suspend initial_suspend(); suspend final_suspend() noexcept;
 void unhandled_exception(); void return_void(); suspend yield_value(int); suspend yield_value(struct pair); }; };
struct pair { int a, b; };
struct M { M(); M(M&&); };
struct mtask { struct promise_type { mtask get_return_object(); suspend initial_suspend(); suspend final_suspend() noexcept;
 void unhandled_exception(); void return_value(M); }; };
struct notask {};
namespace ok_awaits {
task f(){ int &r = co_await valued{};
r = co_await valued{} + 1;
if (co_await valued{}) co_return;
for(;;) co_await suspend();
}
}
namespace ok_yieldlist {
task f(){ co_yield {1,2};
co_yield 3;
}
}
namespace ok_op {
struct d{int n;};
suspend operator co_await(d);
struct m { valued operator co_await();
};
task f(){ co_await d{1};
int i = co_await m{};
}
}
namespace ok_move {
mtask f(){ M m;
co_return m;
}
}
namespace ok_lambda {
void g(){ auto l = [](int x) -> task { co_await suspend{};
co_yield x;
};
l(1);
}
}
namespace ok_member {
struct S { task m(int);
int k;
};
task S::m(int a){ k = co_await valued{};
co_return;
}
}
namespace ok_opnew {
struct T {
struct promise_type { void *operator new(std::size_t, int);
void operator delete(void*);
T get_return_object();
suspend initial_suspend();
suspend final_suspend() noexcept;
void unhandled_exception();
void return_void();
};
};
T f(int){ co_return;
}
}
namespace ok_onfail {
}
void *operator new(std::size_t, const std::nothrow_t &) noexcept;
namespace ok_onfail_ {struct T {
struct promise_type { static T get_return_object_on_allocation_failure();
T get_return_object();
suspend initial_suspend();
suspend final_suspend() noexcept;
void unhandled_exception();
void return_void();
};
};
T f(int){ co_return;
}
}
namespace ok_promisector {
struct T {
struct promise_type { promise_type(int, char&);
T get_return_object();
suspend initial_suspend();
suspend final_suspend() noexcept;
void unhandled_exception();
void return_void();
};
};
T f(int, char){ co_return;
}
}
namespace ok_void {
void v();
task f(){ co_return v();
}
}
namespace ok_transform {
struct T {
struct promise_type { T get_return_object();
suspend initial_suspend();
suspend final_suspend() noexcept;
void unhandled_exception();
void return_void();
valued await_transform(int);
};
};
T f(){ int &r = co_await 3;
}
}
namespace ok_retconv {
struct R { R(task);
};
} namespace std { template<> struct coroutine_traits<ok_retconv::R> { using promise_type = task::promise_type;
};
} namespace ok_retconv { R f(){ co_return;
}
}
namespace bad_badsuspend {
struct B { bool await_ready();
int await_suspend(std::coroutine_handle<>);
void await_resume();
};
task f(){ co_await B{};
}
}
namespace bad_awaitint {
task f(){ co_await 3;
}
}
namespace bad_lambdaauto {
void g(){ auto l = [](int x) { co_await suspend{};
};
}
}
namespace bad_constexprlam {
void g(){ auto l = []() constexpr -> task { co_return;
};
}
}
namespace bad_handler {
task f(){ try { } catch (...) { co_await suspend{};
} }
}
namespace bad_uneval {
task f(){ (void)sizeof(co_await valued{});
co_return;
}
}
namespace bad_nofn {
int x = co_await valued{};
}
namespace bad_ctor {
struct S { S(){ co_return;
} };
}
namespace bad_dtor {
struct S { ~S(){ co_return;
} };
}
namespace bad_auto {
auto f(){ co_return;
}
}
namespace bad_variadic {
task f(int, ...){ co_return;
}
}
namespace bad_nounhandled {
struct T {
struct promise_type { T get_return_object();
suspend initial_suspend();
suspend final_suspend() noexcept;
void return_void();
};
};
T f(int){ co_return;
}
}
namespace bad_promisectorbad {
struct T {
struct promise_type { promise_type(int, char&);
T get_return_object();
suspend initial_suspend();
suspend final_suspend() noexcept;
void unhandled_exception();
void return_void();
};
};
T f(int){ co_return;
}
}
namespace bad_onfailthrow {
struct T {
struct promise_type { void *operator new(std::size_t);
static T get_return_object_on_allocation_failure();
T get_return_object();
suspend initial_suspend();
suspend final_suspend() noexcept;
void unhandled_exception();
void return_void();
};
};
T f(int){ co_return;
}
}
namespace bad_opnewbad {
struct T {
struct promise_type { void *operator new(std::size_t, int*);
void operator delete(void*);
T get_return_object();
suspend initial_suspend();
suspend final_suspend() noexcept;
void unhandled_exception();
void return_void();
};
};
T f(int){ co_return;
}
}
namespace bad_copybad {
mtask f(){ static M m;
co_return m;
}
}
namespace bad_label {
task f(){ void *p = &&l;
l: co_return;
}
}
namespace bad_vla {
task f(int n){ int a[n];
co_return;
}
}
namespace bad_return1 {
task f(){ if (0) return task();
co_return;
}
}
