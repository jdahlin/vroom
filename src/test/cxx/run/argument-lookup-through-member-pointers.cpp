/* cxx-run-flags: -std=c++20 */
/* [basic.lookup.argdep]/2: a pointer to a member has the namespaces of its class and of the member's type, a function's
   parameter and return types among them */
namespace library
{
struct Time {
};
template <class F> int adapted(F) { return 1; }
template <class C> struct Callback {
};
}
namespace user
{
struct Destination {
    bool render(int, library::Time) { return true; }
    library::Time now() { return {}; }
    library::Time at;
    int plain = 0;
    int own() { return adapted(&Destination::render); }
};
int parameters() { return adapted(&Destination::render); }
int result() { return adapted(&Destination::now); }
int data() { return adapted(&Destination::at); }
int class_(int library::Time::*p) { return adapted(p); }
template <class T> int dependent(T t) { return adapted(t) + adapted(&Destination::now); }
}
int main()
{
    user::Destination d;
    return d.own() + user::parameters() + user::result() + user::data() + user::class_(nullptr) +
               user::dependent(&user::Destination::at) !=
           7;
}
