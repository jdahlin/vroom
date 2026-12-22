/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.init.ref]/5.4: a conversion function that yields an lvalue gives an
   rvalue reference no binding */
typedef unsigned long u64;
struct Hex { u64 value; operator const u64 &() const; };
struct V { int v; }; struct HV { operator const V &() const; operator V &(); }; struct HW { operator volatile u64 &() const; operator int &() const; };
void t(Hex h, HV hv, HW hw) {
 u64 &&a = h;
}
void t1(HV hv) { V &&b = hv; }
void t2(Hex h) { int &&c = h; }
void t3(HW w) { const V &d = w; }
struct HX { operator volatile V &() const; };
void t4(HX w) { const V &d = w; }
struct HY { operator volatile u64 &() const; };
void t5(HY w) { const u64 &d = w; }
void t6(HY w) { u64 &&d = w; }
void t7(HV hv) { V &&b = static_cast<V &&>(hv); }
void t8(Hex h) { const u64 &d = h; u64 e = h; }
void o(u64 &&) = delete; void o(...); void t9(Hex h, HY y) { o(h); o(y); }
