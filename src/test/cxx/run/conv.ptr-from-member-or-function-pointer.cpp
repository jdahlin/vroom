/* [conv.mem], [conv.ptr]: no standard conversion from a pointer to member or to function to a pointer to an object (Qt's is_convertible<Slot, const char *>) */
struct Q { void s(); void t(int); void n() noexcept; int d; }; struct D : Q {}; template <class T> struct U;
#define C(A, B) __is_convertible(A, B)
int main() { return C(void (Q::*)(), const char *) + 2 * C(int Q::*, const char *) + 4 * C(void (Q::*)(), void *) + 8 * !C(void (Q::*)(), bool) + 16 * !C(void (Q::*)(), void (D::*)()) + 32 * C(void (*)(), const char *) + 64 * !C(decltype(nullptr), const char *)
 + C(void (), const char *) * 128 + C(void, const char *) + C(int[3], const char *) + C(const Q, const char *) + C(void (Q::*&)(), const char *) + C(void (Q::*const)(), const char *) + C(void (Q::*)() const, const char *) + C(double, const char *) + C(U<int> *, const char *); }
enum E1 { a0 }; enum class E2 { z }; static_assert(!C(E1, const char *) && !C(E2, const char *) && !C(E1, void *), "");
void ov(const char *); int ov(void (Q::*)()); static_assert(sizeof(ov(&Q::s)) == 4, "");
