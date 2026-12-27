// [class.access]/2, [class.access.base]/2: members and bases are private or
// public by default as the class-key of the definition says, whatever an
// earlier declaration used.
class Open;
struct Closed;
struct Base {
    int b = 2;
};
struct Open : Base {
    int o = 3;
};
class Closed : Base {
    int c = 4;

  public:
    int sum() const { return b + c; }
};
template <class T> class Later;
template <class T> struct Later : Base {
    T value;
};
template <class T> constexpr bool reads = requires(T t) { t.c; };
static_assert(!reads<Closed>);

int main()
{
    Open open;
    Closed closed;
    Later<int> later;
    later.value = 5;
    return open.o + open.b + closed.sum() + later.value + later.b - 18;
}
