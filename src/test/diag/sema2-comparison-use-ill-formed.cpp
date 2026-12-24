/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: a defaulted comparison whose definition is ill-formed is an error
   where it is first used, and none unused, on clang's lines */
struct Void {
    int a;
    void operator<=>(const Void &) const;
    void operator==(const Void &) const;
};
struct Unused {
    Void v;
    bool operator==(const Unused &) const = default;
};
struct Used {
    Void v;
    bool operator==(const Used &) const = default;
};
bool used = Used() == Used();

template <class T> struct Lost {
    bool operator==(typename T::Type const &) const;
    Lost(int = 0);
};
void lost()
{
    Lost<int> a;
    (void)(a == 0);
}
