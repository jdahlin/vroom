/* rust-run-needs: newer std */
/* conversions between floats and 128 bits, done while compiling and while running */
use std::hint::black_box;

const WIDE: [u128; 5] = [0, 1, u128::MAX, 0xfffffe80000000000000000000000001, 1 << 100];
const SIGNED: [i128; 5] = [0, -5, i128::MIN, i128::MAX, -(1 << 90) - 1];
const FLOATS: [f64; 9] = [
    0.0,
    -1.5,
    1e30,
    -1e30,
    1e39,
    -1e39,
    f64::NAN,
    f64::INFINITY,
    f64::NEG_INFINITY,
];

const fn singles(of: [u128; 5]) -> [f32; 5] {
    [of[0] as f32, of[1] as f32, of[2] as f32, of[3] as f32, of[4] as f32]
}
const fn doubles(of: [i128; 5]) -> [f64; 5] {
    [of[0] as f64, of[1] as f64, of[2] as f64, of[3] as f64, of[4] as f64]
}
const fn unsigned(of: [f64; 9]) -> [u128; 9] {
    let mut made = [0; 9];
    let mut i = 0;
    while i < 9 {
        made[i] = of[i] as u128;
        i += 1;
    }
    made
}
const fn signed(of: [f64; 9]) -> [i128; 9] {
    let mut made = [0; 9];
    let mut i = 0;
    while i < 9 {
        made[i] = of[i] as f32 as i128;
        i += 1;
    }
    made
}

const A: [f32; 5] = singles(WIDE);
const B: [f64; 5] = doubles(SIGNED);
const C: [u128; 9] = unsigned(FLOATS);
const D: [i128; 9] = signed(FLOATS);

fn main() {
    println!("{A:?} {B:?}");
    println!("{C:?}");
    println!("{D:?}");
    assert_eq!(A, singles(black_box(WIDE)));
    assert_eq!(B, doubles(black_box(SIGNED)));
    assert_eq!(C, unsigned(black_box(FLOATS)));
    assert_eq!(D, signed(black_box(FLOATS)));
}
