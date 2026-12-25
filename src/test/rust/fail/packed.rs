#[repr(packed)]
struct P { a: u8, b: u32, c: [u8; 4], d: [u16; 2] }
#[repr(C, packed(4))]
struct F { a: u8, b: u32, c: u64 }
fn main() {
    let p = P { a: 1, b: 2, c: [0; 4], d: [1, 2] };
    let ok = (&p.a, &p.c, &p.c[1]);
    let bad = &p.b;
    let bad2 = &p.d[1];
    println!("{}", p.b);
    let P { b: ref bad3, .. } = p;
    let n = p.b.clone();
    let f = F { a: 1, b: 2, c: 3 };
    let ok2 = &f.b;
    let bad4 = &f.c;
    let raw = &raw const f.c;
}
#[derive(Clone)]
#[repr(packed)]
struct NotCopy { a: u32 }
