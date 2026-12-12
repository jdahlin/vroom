class A {
private:
    int a(int); static int sa(int); static int data_a; virtual int va();
protected:
    int b(int) const; static int sb(int); static const int data_b; virtual int vb();
public:
    int c(int); int cc(int) const; int cv(int) volatile;
    int ccv(int) const volatile; int l() &; int r() &&;
    static int sc(int); virtual int v(int); static int data_c;
};
int A::va() { return 0; } int A::vb() { return 0; }
int A::a(int x) { return x; } int A::sa(int x) { return x; }
int A::b(int x) const { return x; } int A::sb(int x) { return x; }
int A::c(int x) { return x; } int A::cc(int x) const { return x; }
int A::cv(int x) volatile { return x; }
int A::ccv(int x) const volatile { return x; }
int A::l() & { return 0; } int A::r() && { return 0; }
int A::sc(int x) { return x; } int A::v(int x) { return x; }
int A::data_a = 1; const int A::data_b = 2; int A::data_c = 3;

// MSVC: ?va@A@@EEAAHXZ
// MSVC: ?vb@A@@MEAAHXZ
// MSVC: ?a@A@@AEAAHH@Z
// MSVC: ?sa@A@@CAHH@Z
// MSVC: ?b@A@@IEBAHH@Z
// MSVC: ?sb@A@@KAHH@Z
// MSVC: ?c@A@@QEAAHH@Z
// MSVC: ?cc@A@@QEBAHH@Z
// MSVC: ?cv@A@@QECAHH@Z
// MSVC: ?ccv@A@@QEDAHH@Z
// MSVC: ?l@A@@QEGAAHXZ
// MSVC: ?r@A@@QEHAAHXZ
// MSVC: ?sc@A@@SAHH@Z
// MSVC: ?v@A@@UEAAHH@Z
// MSVC: ?data_a@A@@0HA
// MSVC: ?data_b@A@@1HB
// MSVC: ?data_c@A@@2HA
