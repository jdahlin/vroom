/* f128, which is its bits and is calculated on them, without its library */
#![feature(f128, f16)]

const THIRD: f128 = 1.0 / 3.0;
static TABLE: [f128; 3] = [THIRD, -1.5, 1.189731495357231765085759326628007016e4932];

#[repr(C)]
#[derive(Clone, Copy)]
struct Pair {
    a: u8,
    b: f128,
}

fn bits(x: f128) -> u128 {
    unsafe { core::mem::transmute(x) }
}

fn of_bits(x: u128) -> f128 {
    unsafe { core::mem::transmute(x) }
}

#[inline(never)]
fn operate(x: f128, y: f128) -> [f128; 5] {
    [x + y, x - y, x * y, x / y, x % y]
}

#[inline(never)]
extern "C" fn pass(x: f128, n: i32, pair: Pair, list: [f128; 2]) -> f128 {
    x * n as f128 + pair.b * pair.a as f128 - list[1]
}

fn name(x: f128) -> &'static str {
    match x {
        0.0 => "zero",
        1.0..=2.0 => "small",
        _ => "other",
    }
}

fn main() {
    for made in operate(5.5, 0.1) {
        println!("{:x}", bits(made));
    }
    /* (subnormal; an infinity; no number) */
    let least = of_bits(1);
    for made in operate(least, 0.75) {
        println!("{:x}", bits(made));
    }
    println!("{:x} {}", bits(TABLE[2] * 2.0), bits(TABLE[2] - TABLE[2]));
    println!("{:x} {:x} {:x}", bits(TABLE[0]), bits(TABLE[1]), bits(1_0.5e-3_0f128));
    println!("{} {} {}", 300.5f128 as u8, -7.9f128 as i32, -1e30f128 as i128);
    println!("{:x} {:x}", bits(u128::MAX as f128), bits(i64::MIN as f128));
    println!("{} {} {}", THIRD as f64, THIRD as f32, THIRD as f16 as f64);
    println!("{:x} {:x}", bits(0.1f64 as f128), bits(5e-324f64 as f128));
    println!("{} {} {}", name(0.0), name(1.5), name(-1.5));
    let nan = 0.0f128 / 0.0;
    println!("{} {} {} {}", nan == nan, nan != nan, nan < 1.0, nan >= 1.0);
    let mut pair = Pair { a: 3, b: 0.5 };
    pair.b += 1f128;
    pair.b = -pair.b;
    println!("{} {}", pass(10.0, 7, pair, [1.0, 2.0]) as f64, core::mem::size_of::<Pair>());
}
