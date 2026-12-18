// Boost.Cobalt impl/channel.hpp:96: a member of a member class of a class
// template defined outside, its return type a namespace-qualified template-id
// (no typename to judge).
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
