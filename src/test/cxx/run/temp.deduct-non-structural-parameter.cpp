/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.param]/6 with [temp.deduct.general]/8: a non-type template
// parameter whose type becomes one that is not structural is a deduction
// failure (ANGLE's GetHelper of packed enumerations)
class Private
{
    int p;

  public:
    constexpr Private(int i = 5) : p(i) {}
    int get() const { return p; }
};
enum class E { A, EnumCount };
int get(Private *p) { return p->get(); }
template <class T, T Max = T::EnumCount> int get(T *) { return 1; }
template <class T> constexpr int structural(...) { return 0; }
template <class T, T V = T()> constexpr int structural(int) { return 1; }
int main()
{
    Private p;
    E e{};
    if (get(&p) != 5 || get(&e) != 1)
        return 1;
    return structural<Private>(0) + structural<int>(0) - 1;
}
