/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.res]/8, [impl.clang]: a call no member of the current instantiation
   takes is an error of the instantiation alone (Abseil's raw_hash_set) */
template <class T> struct S
{
    T one(int) const;
    int two(int);
    int two(int, int);
    /* never instantiated */
    void none()
    {
        one();
        this->two();
    }
    int some()
    {
        return two(1) + two(1, 2);
    }
};
template <class T> T S<T>::one(int i) const { return i; }
template <class T> int S<T>::two(int i) { return i; }
template <class T> int S<T>::two(int i, int j) { return i + j; }
int main()
{
    S<int> s;
    return s.some() + s.one(1) - 5;
}
