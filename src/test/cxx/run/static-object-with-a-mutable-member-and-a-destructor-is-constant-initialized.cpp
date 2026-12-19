/* cxx-run-flags: -std=c++20 */
// [basic.start.static]/2: the constructor's initialization of a mutable member of a
// class with a destructor is constant initialization, so x holds 1 before
// the dynamic initialization of z reads it (boost smart_ptr sp_constexpr_test2).
struct W { int *pi_; constexpr W() noexcept : pi_(0) {} };
template<class T> struct wp { T *px; W pn; constexpr wp() noexcept : px(0), pn() {} };
template<class T> struct esft {
    mutable wp<T> weak_this_;
protected:
    constexpr esft() noexcept {}
    constexpr esft(esft const &) noexcept {}
    esft &operator=(esft const &) noexcept { return *this; }
    ~esft() noexcept {}
};
struct X : esft<X> { int v_; constexpr X() noexcept : v_(1) {} };
struct Z { Z(); };
static Z z;
static X x;
int bad;
Z::Z() { bad = x.v_ != 1; }
int main() { return bad; }
