/* An attribute after the } of an explicit specialization's class
   ([ext:gnu_attributes]; libstdc++'s auto_ptr<void>) */
template<typename T> struct A { static constexpr int v = 1; };
template<> struct A<void> {
    static constexpr int v = 2;
} __attribute__((deprecated));

int main()
{
    return A<int>::v == 1 ? 0 : 1;
}
