/* cxx-run-flags: -std=c++20 -fsema2 */
// [ext:gnu_zero_length_array]: no element is made, whose class need not have a default constructor
struct Q { int* p; Q(const Q&); Q(int); ~Q(); };
struct At { At(const Q& q) : m(q) {} Q m; };
struct Base { unsigned n; Base(unsigned k) : n(k) {} };
struct H : Base { At arr[0]; H(int) : Base(1) {} H(const H& o) : Base(o) {} ~H() {} };
template<class T> struct G { unsigned n; T arr[0]; G() : n(1) {} G(int) : n(1) {} };
int main() { H h(1); H i(h); G<At> g; return i.n + g.n - 2; }
Q::Q(int) {} Q::~Q() {} Q::Q(const Q&) {}
