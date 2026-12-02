/* [namespace.udir], [temp.res]: a using-directive in a function template's
   body applies to the names after it when the body is instantiated
   (libc++'s __convert_to_timespec: using namespace chrono; seconds ...) */
namespace st {
namespace chr { template <class R> struct dur { R v; }; typedef dur<long long> secs; template <class T, class U> T cast(U u) { return T{u.v / 1000}; } }
template <class T> T conv(const chr::dur<int> &n) {
  using namespace chr;
  secs s = cast<secs>(n);
  T t{};
  t.a = s.v;
  return t;
}
}
struct TS { long long a; };
int main() { return st::conv<TS>(st::chr::dur<int>{5000}).a == 5 ? 0 : 1; }
