/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.copy.assign]/7: an implicit assignment operator is deleted where the member's is private, also when a template argument asks */
struct Zone {
    Zone() {}
    Zone(Zone &&) {}
    Zone &operator=(const Zone &) { return *this; }
    Zone &operator=(Zone &&) { return *this; }
};
class State {
  public:
    State() {}
    State(State &&) = default;
    State &operator=(State &&) = default;
    void split(const State &from) { *this = from; }

  private:
    State &operator=(const State &) = default;
    Zone z;
};
struct Saved {
    ~Saved() {}
    State state;
};
template <bool B> struct Constant {
    static constexpr bool value = B;
};
template <class T> struct Assignable : Constant<__is_assignable(T &, const T &)> {
};
int main()
{
    State a, b;
    a.split(b);
    return Constant<__is_assignable(Saved &, const Saved &)>::value || Assignable<Saved>::value ||
           !Assignable<Zone>::value;
}
