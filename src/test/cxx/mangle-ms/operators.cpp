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
// MANGLE: ??HA@@QEAAHH@Z
// MANGLE: ??GA@@QEAAHXZ
// MANGLE: ??DA@@QEAAHH@Z
// MANGLE: ??KA@@QEAAHH@Z
// MANGLE: ??8A@@QEAAHH@Z
// MANGLE: ??AA@@QEAAHH@Z
// MANGLE: ??RA@@QEAAHH@Z
// MANGLE: ??QA@@QEAAHH@Z
// MANGLE: ??EA@@QEAAHXZ
// MANGLE: ??EA@@QEAAHH@Z
// MANGLE: ??YA@@QEAAHH@Z
// MANGLE: ??_0A@@QEAAHH@Z
// MANGLE: ??_4A@@QEAAHH@Z
// MANGLE: ??_3A@@QEAAHH@Z
// MANGLE: ??H@YAHUX@@H@Z
// MANGLE: ??Dn@@YAHUB@0@H@Z
