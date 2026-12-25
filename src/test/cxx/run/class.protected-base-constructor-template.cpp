/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.protected]/1: a derived class's mem-initializer names the base's
// protected constructor template, whose instantiation constructs a base of
// its own (ANGLE's TSymbol, privately derived from NonCopyable)
class NonCopyable
{
  protected:
    constexpr NonCopyable() = default;
    ~NonCopyable() = default;
};
class Symbol : NonCopyable
{
  protected:
    template <int N> constexpr Symbol(const int (&a)[N]) : v(N + a[0]) {}
    int v;
};
constexpr int one[2] = {1, 2};
class Variable : public Symbol
{
  public:
    constexpr Variable(int k) : Symbol(one), w(k) {}
    template <class T> constexpr Variable(T, int k) : Symbol(one), w(k) {}
    int sum() const { return v + w; }

  private:
    int w;
};
int main() { return Variable(4).sum() - 7 + Variable('c', 1).sum() - 4; }
