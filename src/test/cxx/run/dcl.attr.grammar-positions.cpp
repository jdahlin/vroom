// [dcl.attr.grammar]/5: attributes that change nothing generated, in each
// position an attribute-specifier-seq (and GCC's syntax) has.
#define LB [[clang::lifetimebound]]
#define GUARD __attribute__((guarded_by(mu)))
#define EXCL __attribute__((exclusive_locks_required(mu)))

struct __attribute__((capability("mutex"))) Mutex {};
class __attribute__((lockable)) __attribute__((warn_unused_result)) Spin {
  public:
    int held = 1;
};
class [[clang::annotate("x")]] [[maybe_unused]] Noted { };

Mutex mu;
int counter GUARD = 0;

enum [[maybe_unused]] Color { red [[maybe_unused]], green };
enum class __attribute__((annotate("e"))) Mode : int { on = 3 };

class Alias {
  public:
    explicit Alias(int v) : value_(v) {}
    int *operator->() LB { return &value_; }
    const int *operator->() const LB { return &value_; }
    int &operator*() & LB { return value_; }
    int get() const noexcept [[foo::unknown]] { return value_; }
    auto twice() const LB -> int { return 2 * value_; }
    int locked() EXCL { return counter + value_; }

  private:
    int value_;
};

template <class T> struct [[clang::annotate("t")]] Box {
    T item;
    T &ref() LB { return item; }
    friend int open(const Box &b) [[foo::unknown]] { return int(b.item); }
};

int __attribute__((annotate("a"))) after_type(int p __attribute__((lifetimebound)));
int after_type(int [[foo::unknown]] p) { return p; }
int *[[foo::unknown]] same(int *__attribute__((annotate("p"))) p) { return p; }

struct Bits {
    int low : 3 __attribute__((unused));
};

class __attribute__((capability("mutex"))) [[gnu::warn_unused]] Warned {
  public:
    int v = 0;
};

[[clang::always_inline]] inline constexpr int page_size();
[[clang::always_inline]] inline constexpr int page_size() { return 0; }

int main() {
    Alias a(4);
    Box<int> box{5};
    Spin spin;
    Bits bits{2};
    int sum = *a.operator->() + *a + a.get() + a.twice() + a.locked();
    sum += box.ref() + open(box) + spin.held + bits.low;
    int arr[2] = {1, 2};
    for (__attribute__((unused)) int x : arr)
        sum += x;
    if ([[maybe_unused]] int y = after_type(3))
        sum += y;
    [[foo::unknown]] sum += *same(&sum);
    __attribute__((annotate("s")));
    sum += int(Mode::on) + green;
    auto l = []() __attribute__((annotate("l"))) { return 1; };
    sum += l();
    // 4+4+4+8+4 = 24; +5+5+1+2 = 37; +3 = 40; +3 = 43; doubled 86;
    // +3+1 = 90; +1 = 91
    return sum + page_size() + Warned().v != 91;
}
