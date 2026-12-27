/* #[repr(...)] */
#[repr(C)] fn a() {}
#[repr(u8)] struct B;
#[repr(packed)] enum C { A }
#[repr(align(3))] struct D;
#[repr(align("8"))] struct E;
#[repr(align = 8)] struct F;
#[repr(align)] struct G;
#[repr(foo)] struct H;
#[repr(u8, u16)] enum I { A }
#[repr(C, u8)] enum J { A }
#[repr(C, u8)] enum K { A(u8) }
#[repr(C, transparent)] struct L;
#[repr(packed, align(8))] struct M;
#[repr(packed, packed(4))] struct N;
#[repr(C())] struct O;
#[repr("C")] struct P;
#[repr(align(8, 9))] struct Q;
#[repr(Rust, C)] struct R;
#[repr(C = "a")] struct S;
#[repr(u8)] enum T {}
#[repr(C)] type U = u8;
fn main() {}
