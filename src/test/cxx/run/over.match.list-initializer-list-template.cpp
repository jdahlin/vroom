/* cxx-run-flags: -std=c++20 -fsema2 */
// [over.match.list]/1.1, [temp.deduct.call]/1: an initializer-list constructor
// that is a template is a candidate of the first phase, before the explicit one
namespace std
{
using size_t = decltype(sizeof(0));
template <class E> class initializer_list
{
    const E *first;
    size_t count;

  public:
    constexpr size_t size() const { return count; }
};
} // namespace std

enum class Blend { normal };
enum class Mode { on };
template <class T> constexpr bool is_option = false;
template <> constexpr bool is_option<Blend> = true;
template <> constexpr bool is_option<Mode> = true;

struct Options {
    template <class T>
        requires is_option<T>
    Options(std::initializer_list<T> l) : chosen(10 + int(l.size()))
    {
    }
    template <class T>
        requires is_option<T>
    explicit Options(T) : chosen(2)
    {
    }
    template <class T, class U, class... Rest>
        requires is_option<T>
    Options(T, U, Rest... rest) : chosen(3)
    {
    }
    template <class... More> Options(const Options &, More...) : chosen(4) {}
    Options() = default;
    Options(const Options &) = default;
    int chosen = 0;
};
struct Context {
    int draw(Options o = {Blend::normal});
};
int Context::draw(Options o) { return o.chosen; }

int main()
{
    Context c;
    if (c.draw() != 11 || c.draw({}) != 0 || c.draw({Mode::on, Mode::on}) != 12)
        return 1;
    // (no T is deduced from elements of two types: the second phase)
    if (c.draw({Mode::on, Blend::normal}) != 3 || Options(Mode::on).chosen != 2)
        return 2;
    return Options{Options(Mode::on), 1}.chosen != 4;
}
