// [over.match.copy], [temp.deduct]: a class that no constructor template
// converts is asked again once a declaration has changed the answer: a function
// argument-dependent lookup finds, a friend, or a completed class.
/* cxx-run-flags: -std=c++20 */
template <class T> struct Box {};
struct Later;
struct Text {
    int from;
    template <class T, class = decltype(text_of(T()))>
    Text(const T &t) : from(text_of(t)) {}
};
int pick(const Text &t) { return t.from; }
int pick(...) { return 0; }

namespace n
{
struct X {};
int before() { return pick(X()) + pick(X()); }
int text_of(X) { return 1; }
int after() { return pick(X()) + pick(X()); }
} // namespace n

struct Y {};
int friend_before() { return pick(Box<Y>()); }
struct Grants {
    friend int text_of(Box<Y>) { return 2; }
};
int text_of(Box<Y>);
int friend_after() { return pick(Box<Y>()); }

int later_before() { return pick(Box<Later>()); }
struct Later {
    friend int text_of(Box<Later>) { return 4; }
};
int later_after() { return pick(Box<Later>()); }

int main()
{
    return !(n::before() == 0 && n::after() == 2 && friend_before() == 0 &&
             friend_after() == 2 && later_before() == 0 && later_after() == 4);
}
