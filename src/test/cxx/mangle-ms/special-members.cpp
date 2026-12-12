struct A { A(); A(int); A(const A&); ~A(); int x; };
A::A():x(1) {} A::A(int n):x(n) {} A::A(const A& a):x(a.x) {} A::~A() {}
class B { B(int); ~B(); }; B::B(int) {} B::~B() {}
struct V { V(); virtual ~V(); }; V::V() {} V::~V() {}
namespace n { struct C { C(); ~C(); }; C::C() {} C::~C() {} }
// MSVC: ??0A@@QEAA@XZ
// MSVC: ??0A@@QEAA@H@Z
// MSVC: ??0A@@QEAA@AEBU0@@Z
// MSVC: ??1A@@QEAA@XZ
// MSVC: ??0B@@AEAA@H@Z
// MSVC: ??1B@@AEAA@XZ
// MSVC: ??0V@@QEAA@XZ
// MSVC: ??1V@@UEAA@XZ
// MSVC: ??0C@n@@QEAA@XZ
// MSVC: ??1C@n@@QEAA@XZ
