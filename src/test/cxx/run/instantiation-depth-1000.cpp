/* [temp.inst]/17, [implimits]/2: class instantiations nested 1000 deep, as
   libc++'s __log2_imp (65 deep) in Highway's nanobenchmark */
template <unsigned N> struct depth {
    static const unsigned value = depth<N - 1>::value + 1;
};
template <> struct depth<0> {
    static const unsigned value = 0;
};
int main()
{
    if (depth<1000>::value != 1000)
        return 1;
    return 0;
}
