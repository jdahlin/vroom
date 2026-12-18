// Boost.Fiber waker.hpp: waker{ std::move(w) } as a base initializer: a
// non-aggregate base that copies its bytes, [dcl.init.list]/3.2.
typedef unsigned long size_t;
struct context;
class waker {
    context* ctx_{};
    size_t epoch_{};
public:
    waker() = default;
    waker(context* c, const size_t e) : ctx_{c}, epoch_{e} {}
    size_t epoch() const { return epoch_; }
};
struct hook { int next{}; };
struct waker_with_hook : public waker {
    explicit waker_with_hook(waker&& w) : waker{static_cast<waker&&>(w)} {}
    hook h{};
};
int main() { waker w(0, 5); waker_with_hook x(static_cast<waker&&>(w)); return x.epoch() == 5 ? 0 : 1; }
