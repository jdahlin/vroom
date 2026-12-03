/* [temp.arg.nontype]: the address of a static member function of a class
   template specialization, whose definition is instantiated only for its
   use, as a template argument (llvm's FormatVariadicDetails) */
template <class T, class E = void> struct provider {};
template <class T> struct provider<T, int> {
    static int format(const T &v) { return v + 1; }
};
template <int (*F)(const int &)> struct call {
    static int run(int v) { return F(v); }
};
int main()
{
    return call<&provider<int, int>::format>::run(41) == 42 ? 0 : 1;
}
