/* [expr.type.conv]/1: T() of an incomplete class is ill-formed, so a
   requirement of it is not satisfied (partition_alloc's
   requires { std::tuple_size<T>(); }). */
template <class T> struct tuple_size;
template <> struct tuple_size<int> {
    static constexpr int value = 1;
};
template <class T> inline constexpr int extent = 7;
template <class T>
    requires requires { tuple_size<T>(); }
inline constexpr int extent<T> = tuple_size<T>::value;
int main() { return extent<int> + extent<char> - 8; }
