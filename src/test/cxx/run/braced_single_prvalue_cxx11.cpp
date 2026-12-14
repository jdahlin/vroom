/* cxx-run-flags: -std=c++11 */
// T{prvalue of T} before C++17: the copy or move constructor, as T(prvalue)
struct T {
    int v;
    static int copies;
    T(int a) : v(a) {}
    T(const T &o) : v(o.v) { ++copies; }
};
int T::copies = 0;
T make() { return T(5); }
int main() {
    T a{make()};
    T b{T(3)};
    return a.v == 5 && b.v == 3 ? 0 : 1;
}
