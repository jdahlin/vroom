/* rust-run-needs: newer std */
/* f128: its arithmetic on random numbers, conversions, constants and library */
#![feature(f128, f16)]
use std::hint::black_box as b;
fn next(x: &mut u64) -> u64 { *x ^= *x << 13; *x ^= *x >> 7; *x ^= *x << 17; *x }
fn any(s: &mut u64, near: bool) -> f128 {
    let hi = next(s); let lo = next(s);
    let mut bits = (hi as u128) << 64 | lo as u128;
    match next(s) % 8 { 0 => bits &= !0u128 << 64, 1 => bits &= !0u128 << 100, 2 => bits |= (1 << 100) - 1, 3 => bits &= (0xffffu128 << 112) | 0xff, _ => {} }
    if near { bits = bits & !(0x7fffu128 << 112) | ((16383 - 120 + (next(s) % 240) as u128) << 112); }
    else if next(s) % 6 == 0 { bits &= !(0x7ff0u128 << 112); }
    else if next(s) % 6 == 0 { bits |= 0x7ff0u128 << 112; }
    f128::from_bits(bits)
}
fn mix(h: &mut u128, x: f128) { let v = if x.is_nan() { 7 } else { x.to_bits() }; *h = h.wrapping_mul(0x5851f42d4c957f2d14057b7ef767814f).wrapping_add(v ^ 11); }
fn main() {
    let list: [f128; 14] = [0.0, -0.0, 1.0, -1.0, 0.5, 1.5, 2.5, -2.5, 0.1, f128::MAX, f128::MIN_POSITIVE, f128::INFINITY, f128::NEG_INFINITY, f128::from_bits(1)];
    for x in list { for y in list {
        let (x, y) = (b(x), b(y));
        for v in [x + y, x - y, x * y, x / y, x % y, x.max(y), x.min(y), x.copysign(y), x.mul_add(y, 1.0)] {
            if v.is_nan() { print!("nan ") } else { print!("{v:?} ") }
        }
        println!("{} {} {} {} {} {:?} {:?}", x < y, x <= y, x > y, x >= y, x == y, x.partial_cmp(&y), x.total_cmp(&y));
    }}
    for x in list { let x = b(x);
        println!("{} {} {} {} {} {} {}", x as i32, x as u8, x as f32, x as f64, x as i128, x as u128, x as f64 as f32);
        println!("{:?} {:?} {:?} {:?} {:?} {:?} {:x}", x.floor(), x.ceil(), x.trunc(), x.round(), x.round_ties_even(), x.fract().is_nan(), (-x).to_bits());
        println!("{:?} {:?} {:?} {:?}", x.abs(), if x < 0.0 { x } else { x.sqrt() }, x.powi(3).is_nan(), x.signum());
    }
    let mut s = 88172645463325252u64;
    for (near, name) in [(true, "near"), (false, "far")] {
        let mut h = [1u128; 16];
        for _ in 0..b(2000) {
            let (x, y, z) = (any(&mut s, near), any(&mut s, near), any(&mut s, near));
            mix(&mut h[0], x + y); mix(&mut h[1], x - y); mix(&mut h[2], x * y); mix(&mut h[3], x / y);
            if near { mix(&mut h[4], x % y); }
            mix(&mut h[5], x.mul_add(y, z)); mix(&mut h[5], x.mul_add(y, -(x * y)));
            mix(&mut h[6], x.abs().sqrt());
            mix(&mut h[7], x.floor()); mix(&mut h[7], x.ceil()); mix(&mut h[7], x.trunc());
            mix(&mut h[8], x.round()); mix(&mut h[8], x.round_ties_even());
            let d = x as f64; if !d.is_nan() { h[9] = h[9].wrapping_mul(31).wrapping_add(d.to_bits() as u128); }
            let d = x as f32; if !d.is_nan() { h[10] = h[10].wrapping_mul(31).wrapping_add(d.to_bits() as u128); }
            let d = x as f16; if !d.is_nan() { h[11] = h[11].wrapping_mul(31).wrapping_add(d.to_bits() as u128); }
            h[12] = h[12].wrapping_mul(31).wrapping_add(x as i128 as u128).wrapping_mul(3).wrapping_add(x as u128).wrapping_mul(31).wrapping_add(x as i64 as u128).wrapping_add(x as u16 as u128);
            let i = (next(&mut s) as u128) << 64 | next(&mut s) as u128; let i = i >> (next(&mut s) % 128);
            mix(&mut h[13], i as f128); mix(&mut h[13], -(i as i128) as f128); mix(&mut h[13], i as i64 as f128); mix(&mut h[13], i as u32 as f128);
            mix(&mut h[14], f64::from_bits(next(&mut s)) as f128); mix(&mut h[14], f32::from_bits(next(&mut s) as u32) as f128); mix(&mut h[14], f64::from_bits(next(&mut s) >> 12 >> (next(&mut s) % 50)) as f128); mix(&mut h[14], f16::from_bits(next(&mut s) as u16) as f128);
            h[15] = h[15].wrapping_mul(31).wrapping_add((x < y) as u128 | ((x >= z) as u128) << 1 | ((x == x) as u128) << 2);
        }
        for (i, h) in h.iter().enumerate() { println!("{name} {i} {h:x}"); }
    }
    const C: f128 = 1.0 / 3.0; const D: f128 = -C * 2.0 + 7 as f128; static T: [f128; 3] = [C, -1.1, 1f128];
    const E: f128 = C.mul_add(3.0, -1.0); const F: bool = C < D; const G: u32 = (C * 1000.0) as u32;
    println!("{C:?} {D:?} {T:?} {E:?} {F} {G} {}", std::any::type_name::<f128>());
    println!("{:?} {:?} {:?} {:?} {:?}", 1.1f128, 3.14159265358979323846264338327950288419716939937510582097494459230781640628620899f128, 1e4000f128, 6.5e-4966f128, 1_0.5e-3_0f128);
    println!("{:?} {:?} {:?}", std::f128::consts::PI, f128::EPSILON, f128::MIN);
    match b(1.5f128) { 1.5 => println!("y"), _ => println!("n") }
    match b(1.1f64 as f128) { 1.1 => println!("y"), 1.1..=2.0 => println!("in"), _ => println!("n") }
    match b(f128::MAX) { f128::MAX => println!("max"), _ => println!("n") }
    println!("{:?} {:?}", f128::from(3u8), f128::from(1.5f32) + f128::from(1.25f64));
    let mut v = vec![b(3.0f128), 1.0, 2.0]; v.sort_by(|a, b| a.total_cmp(b)); println!("{v:?} {:?} {:?}", v.iter().sum::<f128>(), v.iter().product::<f128>());
    let o = Some(b(2.0f128)); if let Some(x) = o { println!("{:?} {}", x.to_be_bytes(), std::mem::size_of::<Option<f128>>()); }
    println!("{:?}", (b(2.0f128).to_degrees(), b(2.0f128).recip(), b(7.5f128).rem_euclid(-2.0), b(7.5f128).div_euclid(-2.0), b(2.0f128).clamp(0.0, 1.0)));
}
