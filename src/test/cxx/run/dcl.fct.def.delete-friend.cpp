/* [dcl.fct.def.delete]/1, [class.friend]/6: a friend function defined as deleted in its class (Qt's
   friend size_t qHash(QHashDummyValue) = delete), found by argument-dependent lookup only to be refused */
struct Dummy {
    friend constexpr bool operator==(Dummy, Dummy) noexcept { return true; }
    friend constexpr unsigned long hash(Dummy) noexcept = delete;
    friend constexpr unsigned long hash(Dummy, unsigned long) noexcept = delete;
};
template <class T> struct Box {
    friend int hash(Box) = delete;
    friend int size(Box) { return sizeof(T); }
};
struct Plain {
    friend int hash(Plain) { return 7; }
};
template <class T, class = void> constexpr bool has_hash = false;
template <class T> constexpr bool has_hash<T, decltype(void(hash(T())))> = true;
static_assert(!has_hash<Dummy> && !has_hash<Box<int>> && !has_hash<Box<char>>);
static_assert(has_hash<Plain>);
int main()
{
    return Dummy() == Dummy() && size(Box<char>()) == 1 && hash(Plain()) == 7 ? 0 : 1;
}
