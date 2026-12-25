/* cxx-run-flags: -std=c++20 -fsema2 */
// [stmt.ranged], [dcl.type.class.deduct]: for (Ref e : range), whose range depends
struct N { int n; void ref(){} void deref(){} N* next; };
template<class T> struct Ref { T* p; Ref(T& t) : p(&t) {} Ref(const Ref&)=default; ~Ref(){} T* operator->() const { return p; } T& get() const { return *p; } T* ptr() const { return p; } operator T&() const { return *p; } };
template<class T> Ref(T&) -> Ref<T>;
template<class T> struct It { T* p; T& operator*() const { return *p; } It& operator++() { p = p->next; return *this; } bool operator!=(const It& o) const { return p != o.p; } };
template<class T> struct Rng { T* f; It<T> begin() const { return {f}; } It<T> end() const { return {nullptr}; } };
template<class T> struct RIt { T* p; Ref<T> operator*() const { return *p; } RIt& operator++() { p = p->next; return *this; } bool operator!=(const RIt& o) const { return p != o.p; } };
template<class T> struct L { T* f; RIt<T> begin() const { return {f}; } RIt<T> end() const { return {nullptr}; } };
template<class T> int sum(T* f) { int s = 0; for (Ref e : Rng<T>{f}) { if (auto k = (e.get().*&T::n)) s += k; } return s; }
template<class S> int sl(S& l) { int s = 0; for (Ref n : l) s += n.ptr()->n; return s; }
template<class T> int memb(int (T::*b)() const, T* f) { int s = 0; for (Ref e : Rng<T>{f}) if (auto k = (e.get().*b)()) s += k; return s; }
struct Q { Q* next; int v() const { return 4; } };
int main() { N b{2,nullptr}, a{1,&b}; L<N> l{&a}; Q q{nullptr}; auto g = [&](auto& x) { int t = 0; for (Ref r : Rng<N>{&x}) t += r->n; return t; }; return sum(&a) + sl(l) + g(a) + memb(&Q::v, &q) - 13; }
