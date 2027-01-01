// [dcl.fct.def.coroutine], [expr.await], [expr.yield], [stmt.return.coroutine]:
// the promise type, the promise's and the awaiter's members a coroutine
// calls, and the rules that make one ill-formed.
namespace std {
template <class R, class... Args> struct coroutine_traits {
  using promise_type = typename R::promise_type;
};
template <class P = void> struct coroutine_handle {
  static coroutine_handle from_address(void *);
};
template <> struct coroutine_handle<void> {
  template <class P> coroutine_handle(coroutine_handle<P>) noexcept;
};
} // namespace std

struct suspend {
  bool await_ready() noexcept;
  void await_suspend(std::coroutine_handle<>) noexcept;
  void await_resume() noexcept;
};
struct value_awaiter {
  bool await_ready();
  bool await_suspend(std::coroutine_handle<>);
  int await_resume();
};
struct no_resume {
  bool await_ready();
  void await_suspend(std::coroutine_handle<>);
};

struct task {
  struct promise_type {
    task get_return_object();
    suspend initial_suspend();
    suspend final_suspend() noexcept;
    void unhandled_exception();
    void return_value(int);
    suspend yield_value(int);
  };
};
struct void_task {
  struct promise_type {
    void_task get_return_object();
    suspend initial_suspend();
    suspend final_suspend() noexcept;
    void unhandled_exception();
    void return_void();
  };
};
struct both_task {
  struct promise_type {
    both_task get_return_object();
    suspend initial_suspend();
    suspend final_suspend() noexcept;
    void unhandled_exception();
    void return_void();
    void return_value(int);
  };
};
struct throwing_task {
  struct promise_type {
    throwing_task get_return_object();
    suspend initial_suspend();
    suspend final_suspend();
    void unhandled_exception();
    void return_void();
  };
};

task values() {
  int i = co_await value_awaiter{};
  co_yield i;
  co_return i + 1;
}
static_assert(__is_same(decltype(values()), task), "");
void_task nothing() {
  co_await suspend{};
  co_return;
}
void_task returns() {
  co_await suspend{};
  return; // expected-error {{return statement not allowed in coroutine}}
}
void_task resumes() {
  co_await no_resume{}; // expected-error {{no member named 'await_resume'}}
}
void_task yields() {
  co_yield 1; // expected-error {{no member named 'yield_value'}}
}
task no_value() {
  co_return; // expected-error {{no member named 'return_void'}}
}
both_task both() { // expected-error {{the coroutine promise type 'promise_type' declares both 'return_value' and 'return_void'}}
  co_return;
}
throwing_task throws() { // expected-error {{the expression 'co_await __promise.final_suspend()' is required to be non-throwing}}
  co_return;
}
int main() {
  co_return; // expected-error {{'co_return' cannot be used in the 'main' function}}
}
constexpr void_task constant() { /*% error */
  co_return; // expected-error {{'co_return' cannot be used in a constexpr function}}
}
