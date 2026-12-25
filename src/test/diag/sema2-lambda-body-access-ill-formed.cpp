/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [class.access]/4: a declaration in a lambda's body is not of the entity whose template-head, explicit instantiation or return type the lambda-expression is in: its initializer's names are checked there, neither as a friend's nor waived */
class Head { static constexpr int p = 1; template <int N> friend struct Befriended; };
template <int N = [] { int x = Head::p; return x; }()> struct Befriended {};
Befriended<> befriended;

class Plain { static constexpr int p = 1; };
template <int N> struct Number {};
template <class T> void instantiated(T) {}
template void instantiated(Number<[] { int x = Plain::p; return x; }()>);

class Returned { static constexpr int p = 1; friend Number<1> returned(); };
Number<[] { int x = Returned::p; return x; }()> returned() { return {}; }

/* the entity's own names are its own */
class Own { static constexpr int p = 1; template <int N> friend struct Friend; friend Number<1> own(); };
template <int N = Own::p> struct Friend {};
Friend<> of_friend;
Number<Own::p> own() { return {}; }
