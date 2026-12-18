// Boost.Cobalt impl/channel.hpp:96,151: a member of a member class of a class
// template defined outside, its return type a namespace-qualified template-id
// (no typename to judge), also with qualified names in its arguments.
namespace std { template <class P = void> struct handle { P *p; }; }
template <class T> struct channel {
  struct read_op {
    template <class Promise> std::handle<void> await_suspend(std::handle<Promise> h);
  };
};
template <class T>
template <class Promise>
std::handle<void> channel<T>::read_op::await_suspend(std::handle<Promise> h) {
  return std::handle<void>{};
}
int main() { channel<int>::read_op r; std::handle<int> h{}; (void)r.await_suspend(h); return 0; }
namespace sys { struct error_code {}; }
namespace std { template <class A, class B> struct tuple { A a; B b; }; }
template <class T> struct chan2 {
  struct op { std::tuple<sys::error_code, T> resume(const struct tag &); };
};
template <class T>
std::tuple<sys::error_code, T> chan2<T>::op::resume(const struct tag &) { return {sys::error_code{}, T{}}; }
