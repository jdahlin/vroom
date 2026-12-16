/* a substitution failure in a conditional's condition is one for the whole
   expression (harfbuzz's StructAfter) */
template <class T> auto pick(const T &) -> int { return 1; }
template <class T, class = decltype(sizeof(int[sizeof(T) == 1 ? -1 : +1]) > 0 ? 2 : 0)>
int pick(T &) { return 2; }
int main()
{
    char c = 0;
    int m = 0;
    return pick(c) * 10 + pick(m) != 12;
}
