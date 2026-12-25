/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.base.init]/10, [class.mem]/6: a default member initializer is
// looked up in the scope of its class, not of the constructor that uses it:
// a parameter named as a member does not hide the member there
struct Root {
    int n;
    int style() const { return n; }
};
class Builder
{
  public:
    Builder(int cache, const Root &root);
    Builder(const Root &other) : m_root(other), size(1) {}
    int sum() const { return style + twice + size; }

  private:
    const Root &root() const { return m_root; }
    static int cache() { return 5; }
    const Root &m_root;
    int style{root().style()};
    int twice = 2 * cache();
    int size = sizeof(root());
};
Builder::Builder(int cache, const Root &root) : m_root(root)
{
    style += cache;
}
template <class T> struct Holder {
    T value() { return 7; }
    T v = value();
    Holder(char *value) { v += value ? 1 : 0; }
};
int main()
{
    Root r{3};
    if (Builder(20, r).sum() != 3 + 20 + 10 + static_cast<int>(sizeof(Root)))
        return 1;
    if (Builder(r).sum() != 3 + 10 + 1)
        return 2;
    return Holder<int>(nullptr).v - 7;
}
