// Boost.Iostreams mapped_file.cpp: the conversion-type-id of a member's
// out-of-class definition names the class's private typedef, which a member
// may use ([class.access]/6).
// EXPECT: pass
struct S {
private:
    typedef int (S::*safe_bool)();
    int h() { return 0; }
public:
    S() {}
    operator safe_bool() const;
};
S::operator S::safe_bool() const { return &S::h; }
