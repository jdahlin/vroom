/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.variadic]: class templates of a template parameter pack: its
   arguments, an empty one, a pack forwarded as `T...`, an explicit
   specialization, and the members' names with the pack's arguments */
template<class... T> struct Pack { int f() { return 1; } };
template<> struct Pack<char> { int f() { return 2; } };
template<class... T> struct Forward {
    int f() { Pack<T...> p; return p.f(); }
};
template<class H, class... T> struct Head {
    H head;
    Forward<T...> rest;
    int f() { return int(head); }
};
int take(Pack<int, long> *p) { return p->f(); }
int main() {
    Pack<> none;
    Pack<int, long> two;
    if (none.f() != 1 || take(&two) != 1) return 1;
    Forward<char> one;
    if (one.f() != 2) return 2;
    Head<int, char> h;
    h.head = 3;
    if (h.f() != 3 || h.rest.f() != 2) return 3;
    Head<long> alone;
    alone.head = 4;
    if (alone.f() != 4 || alone.rest.f() != 1) return 4;
    return 0;
}
