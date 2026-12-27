// [msvc.table]: virtual function tables and virtual base tables, named by the bases that tell a
// class's tables apart; the deleting and the complete destructors (as cl.exe names them)
struct A { virtual void f(); virtual ~A(); int a; };
struct B { virtual void g(); int b; };
struct Two : A, B { void f() override; void g() override; };
struct V : virtual A { void f() override; int v; };
struct W : virtual A { int w; };
struct Diamond : V, W { void f() override; ~Diamond(); };
struct Left : A {};
struct Right : A {};
struct Twice : Left, Right { void f() override; };
struct Deep : Twice, Two { void f() override; };
namespace n { template <class T> struct Of : B { void g() override {} }; }
void use(void *);
void all()
{
    Two two;
    Diamond diamond;
    Twice twice;
    Deep deep;
    n::Of<int> of;
    use(&two), use(&diamond), use(&twice), use(&deep), use(&of);
}
// MANGLE: ??_7?$Of@H@n@@6B@
// MANGLE: ??_7A@@6B@
// MANGLE: ??_7B@@6B@
// MANGLE: ??_7Deep@@6BA@@@
// MANGLE: ??_7Deep@@6BB@@@
// MANGLE: ??_7Deep@@6BLeft@@@
// MANGLE: ??_7Deep@@6BRight@@@
// MANGLE: ??_7Diamond@@6B@
// MANGLE: ??_7Left@@6B@
// MANGLE: ??_7Right@@6B@
// MANGLE: ??_7Twice@@6BLeft@@@
// MANGLE: ??_7Twice@@6BRight@@@
// MANGLE: ??_7Two@@6BA@@@
// MANGLE: ??_7Two@@6BB@@@
// MANGLE: ??_7V@@6B@
// MANGLE: ??_7W@@6B@
// MANGLE: ??_7type_info@@6B@
// MANGLE: ??_8Diamond@@7BV@@@
// MANGLE: ??_8Diamond@@7BW@@@
// MANGLE: ??_8V@@7B@
// MANGLE: ??_8W@@7B@
// MANGLE: ??_DDiamond@@QEAAXXZ
// MANGLE: ??_DV@@QEAAXXZ
// MANGLE: ??_DW@@QEAAXXZ
// MANGLE: ??_EA@@UEAAPEAXI@Z
// MANGLE: ??_EDeep@@UEAAPEAXI@Z
// MANGLE: ??_EDeep@@WBA@EAAPEAXI@Z
// MANGLE: ??_EDeep@@WCA@EAAPEAXI@Z
// MANGLE: ??_EDiamond@@$4PPPPPPPM@A@EAAPEAXI@Z
// MANGLE: ??_EDiamond@@UEAAPEAXI@Z
// MANGLE: ??_ELeft@@UEAAPEAXI@Z
// MANGLE: ??_ERight@@UEAAPEAXI@Z
// MANGLE: ??_ETwice@@UEAAPEAXI@Z
// MANGLE: ??_ETwice@@WBA@EAAPEAXI@Z
// MANGLE: ??_ETwo@@UEAAPEAXI@Z
// MANGLE: ??_EV@@UEAAPEAXI@Z
// MANGLE: ??_EW@@UEAAPEAXI@Z
// MANGLE: ??_R0?AU?$Of@H@n@@@8
// MANGLE: ??_R0?AUA@@@8
// MANGLE: ??_R0?AUB@@@8
// MANGLE: ??_R0?AUDeep@@@8
// MANGLE: ??_R0?AUDiamond@@@8
// MANGLE: ??_R0?AULeft@@@8
// MANGLE: ??_R0?AURight@@@8
// MANGLE: ??_R0?AUTwice@@@8
// MANGLE: ??_R0?AUTwo@@@8
// MANGLE: ??_R0?AUV@@@8
// MANGLE: ??_R0?AUW@@@8
// MANGLE: ??_R1A@?0A@EA@?$Of@H@n@@8
// MANGLE: ??_R1A@?0A@EA@A@@8
// MANGLE: ??_R1A@?0A@EA@B@@8
// MANGLE: ??_R1A@?0A@EA@Deep@@8
// MANGLE: ??_R1A@?0A@EA@Diamond@@8
// MANGLE: ??_R1A@?0A@EA@Left@@8
// MANGLE: ??_R1A@?0A@EA@Right@@8
// MANGLE: ??_R1A@?0A@EA@Twice@@8
// MANGLE: ??_R1A@?0A@EA@Two@@8
// MANGLE: ??_R1A@?0A@EA@V@@8
// MANGLE: ??_R1A@?0A@EA@W@@8
// MANGLE: ??_R1A@?0A@EC@A@@8
// MANGLE: ??_R1A@A@3FA@A@@8
// MANGLE: ??_R1BA@?0A@EA@B@@8
// MANGLE: ??_R1BA@?0A@EA@Right@@8
// MANGLE: ??_R1BA@?0A@EA@W@@8
// MANGLE: ??_R1BA@?0A@EC@A@@8
// MANGLE: ??_R1CA@?0A@EA@Two@@8
// MANGLE: ??_R1CA@?0A@EC@A@@8
// MANGLE: ??_R1DA@?0A@EA@B@@8
// MANGLE: ??_R2?$Of@H@n@@8
// MANGLE: ??_R2A@@8
// MANGLE: ??_R2B@@8
// MANGLE: ??_R2Deep@@8
// MANGLE: ??_R2Diamond@@8
// MANGLE: ??_R2Left@@8
// MANGLE: ??_R2Right@@8
// MANGLE: ??_R2Twice@@8
// MANGLE: ??_R2Two@@8
// MANGLE: ??_R2V@@8
// MANGLE: ??_R2W@@8
// MANGLE: ??_R3?$Of@H@n@@8
// MANGLE: ??_R3A@@8
// MANGLE: ??_R3B@@8
// MANGLE: ??_R3Deep@@8
// MANGLE: ??_R3Diamond@@8
// MANGLE: ??_R3Left@@8
// MANGLE: ??_R3Right@@8
// MANGLE: ??_R3Twice@@8
// MANGLE: ??_R3Two@@8
// MANGLE: ??_R3V@@8
// MANGLE: ??_R3W@@8
// MANGLE: ??_R4?$Of@H@n@@6B@
// MANGLE: ??_R4A@@6B@
// MANGLE: ??_R4B@@6B@
// MANGLE: ??_R4Deep@@6BA@@@
// MANGLE: ??_R4Deep@@6BB@@@
// MANGLE: ??_R4Deep@@6BLeft@@@
// MANGLE: ??_R4Deep@@6BRight@@@
// MANGLE: ??_R4Diamond@@6B@
// MANGLE: ??_R4Left@@6B@
// MANGLE: ??_R4Right@@6B@
// MANGLE: ??_R4Twice@@6BLeft@@@
// MANGLE: ??_R4Twice@@6BRight@@@
// MANGLE: ??_R4Two@@6BA@@@
// MANGLE: ??_R4Two@@6BB@@@
// MANGLE: ??_R4V@@6B@
// MANGLE: ??_R4W@@6B@
// MANGLE: ?f@Deep@@WBA@EAAXXZ
// MANGLE: ?f@Deep@@WCA@EAAXXZ
// MANGLE: ?f@Diamond@@$4PPPPPPPM@A@EAAXXZ
// MANGLE: ?f@Twice@@WBA@EAAXXZ
