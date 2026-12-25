/* cxx-run-flags: -std=c++20 -fsema2 -fms-compatibility */
// [impl.clang] -fms-compatibility: a dependent base class is not examined before the namespaces
extern "C" int printf(const char *, ...);
namespace units { template <class V> struct Length { static constexpr int id = 5; }; }
template <class C> struct Numeric;
template <class V> struct Numeric<units::Length<V>> { using units = units::Length<V>; using Raw = V; };
template <class V> struct Length : Numeric<units::Length<V>> {
    using Base = Numeric<units::Length<V>>;
    static int id() { return units::Length<V>::id + int(sizeof(typename Base::Raw)); }
};
int main() { printf("%d\n", Length<char>::id()); }
