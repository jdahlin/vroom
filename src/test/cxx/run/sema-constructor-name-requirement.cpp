/* [class.qual]/2: T::T in a type requirement names the constructor, so that
   the requirement is not met */
/* cxx-run-flags: -std=c++20 -Werror */
template <class T>
concept Clock = requires {
    typename T::time_point;
    typename T::duration;
};
struct time_point {
    using duration = int;
};
struct duration {
    using time_point = int;
};
struct Steady {
    struct time_point {};
    using duration = int;
};
static_assert(Clock<Steady> && !Clock<time_point> && !Clock<duration>);
int main() { return 0; }
