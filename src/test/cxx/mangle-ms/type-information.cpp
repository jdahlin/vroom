// [msvc.table]: type descriptors, base class descriptors and arrays, hierarchies and complete
// object locators (as cl.exe names them)
class type_info;
struct A { virtual ~A(); };
struct B { virtual void g(); };
class C : public A, private B { public: void g() override; };
struct V : virtual A { V() {} int v; };
struct D : V, protected B { D() {} };
enum class Colour { red };
namespace n { template <class T, int i> struct Of : A {}; }
void use(const void *);
void all(A *a)
{
    use(dynamic_cast<C *>(a));
    use(dynamic_cast<D *>(a));
    use(dynamic_cast<n::Of<Colour, 3> *>(a));
    C c;
    D d;
    n::Of<Colour, 3> of;
    use(&c), use(&d), use(&of);
}
// MANGLE: ??0?$Of@W4Colour@@$02@n@@QEAA@XZ
// MANGLE: ??1?$Of@W4Colour@@$02@n@@UEAA@XZ
// MANGLE: ??_7?$Of@W4Colour@@$02@n@@6B@
// MANGLE: ??_7A@@6B@
// MANGLE: ??_7B@@6B@
// MANGLE: ??_7C@@6BA@@@
// MANGLE: ??_7C@@6BB@@@
// MANGLE: ??_7D@@6BB@@@
// MANGLE: ??_7D@@6BV@@@
// MANGLE: ??_7V@@6B@
// MANGLE: ??_7type_info@@6B@
// MANGLE: ??_8D@@7B@
// MANGLE: ??_8V@@7B@
// MANGLE: ??_DD@@QEAAXXZ
// MANGLE: ??_DV@@QEAAXXZ
// MANGLE: ??_E?$Of@W4Colour@@$02@n@@UEAAPEAXI@Z
// MANGLE: ??_EA@@UEAAPEAXI@Z
// MANGLE: ??_EC@@UEAAPEAXI@Z
// MANGLE: ??_ED@@UEAAPEAXI@Z
// MANGLE: ??_EV@@UEAAPEAXI@Z
// MANGLE: ??_R0?AU?$Of@W4Colour@@$02@n@@@8
// MANGLE: ??_R0?AUA@@@8
// MANGLE: ??_R0?AUB@@@8
// MANGLE: ??_R0?AUD@@@8
// MANGLE: ??_R0?AUV@@@8
// MANGLE: ??_R0?AVC@@@8
// MANGLE: ??_R17?0A@EA@V@@8
// MANGLE: ??_R17?0A@EN@B@@8
// MANGLE: ??_R1A@73FA@A@@8
// MANGLE: ??_R1A@?0A@EA@?$Of@W4Colour@@$02@n@@8
// MANGLE: ??_R1A@?0A@EA@A@@8
// MANGLE: ??_R1A@?0A@EA@B@@8
// MANGLE: ??_R1A@?0A@EA@C@@8
// MANGLE: ??_R1A@?0A@EA@D@@8
// MANGLE: ??_R1A@?0A@EA@V@@8
// MANGLE: ??_R1A@?0A@EN@B@@8
// MANGLE: ??_R1A@A@3FA@A@@8
// MANGLE: ??_R2?$Of@W4Colour@@$02@n@@8
// MANGLE: ??_R2A@@8
// MANGLE: ??_R2B@@8
// MANGLE: ??_R2C@@8
// MANGLE: ??_R2D@@8
// MANGLE: ??_R2V@@8
// MANGLE: ??_R3?$Of@W4Colour@@$02@n@@8
// MANGLE: ??_R3A@@8
// MANGLE: ??_R3B@@8
// MANGLE: ??_R3C@@8
// MANGLE: ??_R3D@@8
// MANGLE: ??_R3V@@8
// MANGLE: ??_R4?$Of@W4Colour@@$02@n@@6B@
// MANGLE: ??_R4A@@6B@
// MANGLE: ??_R4B@@6B@
// MANGLE: ??_R4C@@6BA@@@
// MANGLE: ??_R4C@@6BB@@@
// MANGLE: ??_R4D@@6BB@@@
// MANGLE: ??_R4D@@6BV@@@
// MANGLE: ??_R4V@@6B@
