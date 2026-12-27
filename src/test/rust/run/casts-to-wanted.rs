// `e as _`: e's own type is not the one wanted
#![allow(overflowing_literals)]
const M: u32 = -1 as _;
fn g(x: u16) -> u16 {
    x
}
fn main() {
    let x: u64 = -1 as _;
    let y: u8 = 300 as _;
    let v: [u64; 1] = [-1 as _];
    let z: u8 = (-1) as _;
    let w: u8 = { -1 } as _;
    println!("{x} {y} {M} {} {} {z} {w}", v[0], g(-1 as _));
    let c: char = 97u8 as _;
    let f: f32 = 2.5f64 as _;
    let n = 7u8 as _;
    println!("{c} {f} {}", g(n));
    let p: *const i8 = [1u8, 255].as_ptr() as _;
    println!("{}", unsafe { *p.add(1) });
    // an f32 is rounded once, not to an f64 first
    const F: f32 = 1.00000005960464477540;
    static G: [f32; 2] = [1.00000005960464477540, -1.00000005960464477540];
    let h: f32 = 1.00000005960464477540;
    println!("{h} {} {} {}", F == h, G[0] == h, -G[1] == h);
}
