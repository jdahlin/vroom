/* f16, which is its bits and is calculated as an f32, without its library */
#![feature(f16)]

const THIRD: f16 = 1.0 / 3.0;
static TABLE: [f16; 3] = [THIRD, -1.5, 65504.0];

struct Pair {
    a: u8,
    b: f16,
}

#[inline(never)]
fn operate(x: f16, y: f16) -> [f16; 5] {
    [x + y, x - y, x * y, x / y, x % y]
}

#[inline(never)]
fn round_trip(x: f64) -> f64 {
    x as f16 as f64
}

fn name(x: f16) -> &'static str {
    match x {
        0.0 => "zero",
        1.0..=2.0 => "small",
        _ => "other",
    }
}

fn main() {
    for made in operate(5.5, 2.0) {
        println!("{}", made as f64);
    }
    /* (to the nearest, the even one of two; subnormal; too large) */
    for x in [2049.0, 2051.0, 5.960464477539063e-8, 2.9802322387695312e-8, 65519.0, 65520.0] {
        println!("{}", round_trip(x) * 16777216.0);
    }
    println!("{} {} {}", TABLE[0] as f64, TABLE[1] as f64, TABLE[2] as f64);
    println!("{} {} {}", 300.5f16 as u8, -7.9f16 as i32, 70000i32 as f16 as f64 > 1e300);
    println!("{} {} {}", name(0.0), name(1.5), name(-1.5));
    let nan = 0.0f16 / 0.0;
    println!("{} {} {}", nan == nan, nan != nan, nan < 1.0);
    let mut pair = Pair { a: 1, b: 0.5 };
    pair.b += 1f16;
    pair.b = -pair.b;
    println!("{} {} {}", pair.a, pair.b as f64, core::mem::size_of::<Pair>());
}
