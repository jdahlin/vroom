// [msvc.table]: the functions a virtual function table holds in place of a class's own: `this`
// adjusted by a constant, by a vtordisp and by a virtual base table, a covariant result; and the
// functions pointers to virtual member functions hold (as cl.exe names them)
struct A { virtual int f(int); virtual ~A(); int a; };
struct B { virtual int g(); virtual B *self(); int b; };
struct Lead { virtual void h(); int l; };
struct Adjusted : Lead, B { int g() override; Adjusted *self() override; };
struct V : virtual A { V() {} int f(int) override; int v; };
struct Under : Lead, V { Under() {} int under; };
struct Ends : Under, virtual B { Ends() {} ~Ends() {} Ends *self() override; };
struct Hidden : virtual A { Hidden() {} private: int f(int) override; };
struct Guarded : Lead, B { protected: int g() override; };
void use(void *);
Adjusted *made() { return new Adjusted; }
void all()
{
    V v;
    Under under;
    Ends ends;
    Hidden hidden;
    Guarded guarded;
    use(&v), use(&under), use(&ends), use(&hidden), use(&guarded);
}
int through(A *a, B *b, int (A::*f)(int), int (B::*g)()) { return (a->*f)(1) + (b->*g)(); }
int pointers(A *a, B *b) { return through(a, b, &A::f, &B::g); }
// MANGLE: ??_7A@@6B@
// MANGLE: ??_7Adjusted@@6BB@@@
// MANGLE: ??_7Adjusted@@6BLead@@@
// MANGLE: ??_7B@@6B@
// MANGLE: ??_7Ends@@6B@
// MANGLE: ??_7Ends@@6BLead@@@
// MANGLE: ??_7Ends@@6BV@@@
// MANGLE: ??_7Guarded@@6BB@@@
// MANGLE: ??_7Guarded@@6BLead@@@
// MANGLE: ??_7Hidden@@6B@
// MANGLE: ??_7Lead@@6B@
// MANGLE: ??_7Under@@6BLead@@@
// MANGLE: ??_7Under@@6BV@@@
// MANGLE: ??_7V@@6B@
// MANGLE: ??_7type_info@@6B@
// MANGLE: ??_8Ends@@7B@
// MANGLE: ??_8Hidden@@7B@
// MANGLE: ??_8Under@@7B@
// MANGLE: ??_8V@@7B@
// MANGLE: ??_9A@@$BA@AA
// MANGLE: ??_9B@@$BA@AA
// MANGLE: ??_DEnds@@QEAAXXZ
// MANGLE: ??_DHidden@@QEAAXXZ
// MANGLE: ??_DUnder@@QEAAXXZ
// MANGLE: ??_DV@@QEAAXXZ
// MANGLE: ??_EA@@UEAAPEAXI@Z
// MANGLE: ??_EEnds@@$4PPPPPPPM@A@EAAPEAXI@Z
// MANGLE: ??_EEnds@@UEAAPEAXI@Z
// MANGLE: ??_EHidden@@$4PPPPPPPM@A@EAAPEAXI@Z
// MANGLE: ??_EHidden@@UEAAPEAXI@Z
// MANGLE: ??_EUnder@@$4PPPPPPPM@A@EAAPEAXI@Z
// MANGLE: ??_EUnder@@UEAAPEAXI@Z
// MANGLE: ??_EV@@$4PPPPPPPM@A@EAAPEAXI@Z
// MANGLE: ??_EV@@UEAAPEAXI@Z
// MANGLE: ??_R0?AUA@@@8
// MANGLE: ??_R0?AUAdjusted@@@8
// MANGLE: ??_R0?AUB@@@8
// MANGLE: ??_R0?AUEnds@@@8
// MANGLE: ??_R0?AUGuarded@@@8
// MANGLE: ??_R0?AUHidden@@@8
// MANGLE: ??_R0?AULead@@@8
// MANGLE: ??_R0?AUUnder@@@8
// MANGLE: ??_R0?AUV@@@8
// MANGLE: ??_R1A@?0A@EA@A@@8
// MANGLE: ??_R1A@?0A@EA@Adjusted@@8
// MANGLE: ??_R1A@?0A@EA@B@@8
// MANGLE: ??_R1A@?0A@EA@Ends@@8
// MANGLE: ??_R1A@?0A@EA@Guarded@@8
// MANGLE: ??_R1A@?0A@EA@Hidden@@8
// MANGLE: ??_R1A@?0A@EA@Lead@@8
// MANGLE: ??_R1A@?0A@EA@Under@@8
// MANGLE: ??_R1A@?0A@EA@V@@8
// MANGLE: ??_R1A@A@3FA@A@@8
// MANGLE: ??_R1A@BA@3FA@A@@8
// MANGLE: ??_R1A@BA@7FA@B@@8
// MANGLE: ??_R1BA@?0A@EA@B@@8
// MANGLE: ??_R1BA@?0A@EA@V@@8
// MANGLE: ??_R2A@@8
// MANGLE: ??_R2Adjusted@@8
// MANGLE: ??_R2B@@8
// MANGLE: ??_R2Ends@@8
// MANGLE: ??_R2Guarded@@8
// MANGLE: ??_R2Hidden@@8
// MANGLE: ??_R2Lead@@8
// MANGLE: ??_R2Under@@8
// MANGLE: ??_R2V@@8
// MANGLE: ??_R3A@@8
// MANGLE: ??_R3Adjusted@@8
// MANGLE: ??_R3B@@8
// MANGLE: ??_R3Ends@@8
// MANGLE: ??_R3Guarded@@8
// MANGLE: ??_R3Hidden@@8
// MANGLE: ??_R3Lead@@8
// MANGLE: ??_R3Under@@8
// MANGLE: ??_R3V@@8
// MANGLE: ??_R4A@@6B@
// MANGLE: ??_R4Adjusted@@6BB@@@
// MANGLE: ??_R4Adjusted@@6BLead@@@
// MANGLE: ??_R4B@@6B@
// MANGLE: ??_R4Ends@@6B@
// MANGLE: ??_R4Ends@@6BLead@@@
// MANGLE: ??_R4Ends@@6BV@@@
// MANGLE: ??_R4Guarded@@6BB@@@
// MANGLE: ??_R4Guarded@@6BLead@@@
// MANGLE: ??_R4Hidden@@6B@
// MANGLE: ??_R4Lead@@6B@
// MANGLE: ??_R4Under@@6BLead@@@
// MANGLE: ??_R4Under@@6BV@@@
// MANGLE: ??_R4V@@6B@
// MANGLE: ?f@Hidden@@$0PPPPPPPM@A@EAAHH@Z
// MANGLE: ?f@V@@$4PPPPPPPM@7EAAHH@Z
// MANGLE: ?f@V@@$4PPPPPPPM@A@EAAHH@Z
// MANGLE: ?self@Adjusted@@QEAAPEAUB@@XZ
// MANGLE: ?self@Adjusted@@UEAAPEAU1@XZ
// MANGLE: ?self@B@@UEAAPEAU1@XZ
// MANGLE: ?self@Ends@@$4PPPPPPPM@A@EAAPEAUB@@XZ
// MANGLE: ?self@Ends@@UEAAPEAU1@XZ
