// cxx-run-flags: -std=c++23
// [over.match.oper]/3.2: the unqualified lookup of an operator ignores member
// functions: those of two base classes are no ambiguity in a member function
// of a class derived from both (LibreOffice's SvHeaderTabListBox)
extern "C" int printf(const char *, ...);

struct Source {
    bool operator==(const Source &) const = delete;
};
struct Target {
    bool operator==(const Target &) const = delete;
    bool operator<(const Target &) const = delete;
};
enum class State { Checked, Unchecked };
namespace other {
struct Item {
    int n;
};
bool operator==(const Item &a, const Item &b) { return a.n == b.n; }
} // namespace other
struct Global {
    int n;
};
bool operator<(const Global &a, const Global &b) { return a.n < b.n; }

struct Box : Source, Target {
    bool operator<(int n) const { return n == 5; }
    bool state(State s) { return s == State::Checked; }
    bool item(const other::Item &i);
    bool less(const Global &a, const Global &b) { return a < b; }
    bool own() { return *this < 5; }
    template <class T> bool same(T a, T b) { return a == b; }
};
bool Box::item(const other::Item &i) { return i == other::Item{4}; }

int main()
{
    Box box;
    printf("%d %d %d %d %d %d\n", box.state(State::Checked),
           box.state(State::Unchecked), box.item({4}), box.less({1}, {2}),
           box.own(), box.same(other::Item{1}, other::Item{2}));
}
