struct A {
 int operator+(int); int operator-(); int operator*(int); int operator/(int);
 int operator==(int); int operator[](int); int operator()(int); int operator,(int);
 int operator++(); int operator++(int); int operator+=(int); int operator/=(int);
 int operator&=(int); int operator<<=(int);
};
int A::operator+(int){return 0;} int A::operator-(){return 0;}
int A::operator*(int){return 0;} int A::operator/(int){return 0;}
int A::operator==(int){return 0;} int A::operator[](int){return 0;}
int A::operator()(int){return 0;} int A::operator,(int){return 0;}
int A::operator++(){return 0;} int A::operator++(int){return 0;}
int A::operator+=(int){return 0;} int A::operator/=(int){return 0;}
int A::operator&=(int){return 0;} int A::operator<<=(int){return 0;}
struct X {}; int operator+(X, int) {return 0;}
namespace n { struct B {}; int operator*(B, int){return 0;} }
// MSVC: ??HA@@QEAAHH@Z
// MSVC: ??GA@@QEAAHXZ
// MSVC: ??DA@@QEAAHH@Z
// MSVC: ??KA@@QEAAHH@Z
// MSVC: ??8A@@QEAAHH@Z
// MSVC: ??AA@@QEAAHH@Z
// MSVC: ??RA@@QEAAHH@Z
// MSVC: ??QA@@QEAAHH@Z
// MSVC: ??EA@@QEAAHXZ
// MSVC: ??EA@@QEAAHH@Z
// MSVC: ??YA@@QEAAHH@Z
// MSVC: ??_0A@@QEAAHH@Z
// MSVC: ??_4A@@QEAAHH@Z
// MSVC: ??_3A@@QEAAHH@Z
// MSVC: ??H@YAHUX@@H@Z
// MSVC: ??Dn@@YAHUB@0@H@Z
