/* cxx-run-flags: -std=c++17 */
/* [expr.new]/9: a bound of zero is valid, with the braced list of an empty
   pack too (WebKit's B3::Value) */
using size_type = decltype(sizeof 0);
void *operator new(size_type, void *place) noexcept { return place; }
void *operator new[](size_type, void *place) noexcept { return place; }

template <class... A> int *place(void *memory, A... a)
{
    return new (memory) int[sizeof...(a)]{a...};
}
struct Counted {
    static inline int made = 0;
    int value;
    Counted(int v) : value(v) { made++; }
    ~Counted() { made--; }
};
template <class... A> Counted *several(A... a)
{
    return new Counted[sizeof...(a)]{a...};
}
int main()
{
    int memory[3] = {7, 8, 9};
    if (place(memory) != memory || memory[0] != 7)
        return 1;
    place(memory, 1, 2);
    if (memory[0] != 1 || memory[1] != 2 || memory[2] != 9)
        return 2;
    Counted *none = several();
    if (Counted::made)
        return 3;
    delete[] none;
    Counted *two = several(4, 5);
    if (Counted::made != 2 || two[1].value != 5)
        return 4;
    delete[] two;
    return Counted::made;
}
