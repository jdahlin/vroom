const BIG: i128 = -170141183460469231731687303715884105728;
const MASK: u128 = 0xffff_0000_ffff_0000_1234_5678_9abc_def0;
static TABLE: [u128; 3] = [1, u128::MAX, 1 << 100];
#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
struct Pair { small: u8, wide: i128 }
fn add(a: i128, b: i128) -> i128 { a + b }
fn many(a: u8, b: u128, c: u8, d: u128, e: i128, f: u128) -> u128 { a as u128 + b + c as u128 + d + e as u128 + f }
fn kind(x: i128) -> &'static str {
    match x {
        i128::MIN..=-1 => "negative",
        0 => "zero",
        1..=1000 => "small",
        0x1_0000_0000_0000_0000 => "2^64",
        _ => "large",
    }
}
fn factorial(n: u128) -> u128 { if n == 0 { 1 } else { n * factorial(n - 1) } }
fn gcd(mut a: u128, mut b: u128) -> u128 { while b != 0 { let t = a % b; a = b; b = t; } a }
fn main() {
    println!("{} {} {}", BIG, MASK, u128::MAX);
    println!("{:?} {:x} {:#b} {:o}", TABLE, MASK, 5i128, -1i128);
    println!("{:>45}|{:<45}|{:+}", BIG, MASK, 7i128);
    println!("{}", add(1 << 64, -5));
    println!("{}", many(1, 2, 3, 4, 5, 1 << 90));
    for x in [i128::MIN, -1, 0, 5, 1001, 1 << 64, i128::MAX] { println!("{x} {}", kind(x)); }
    println!("{}", factorial(34));
    println!("{}", gcd(factorial(30), 1 << 80));
    let a = 123456789012345678901234567890i128;
    let b = -987654321098765432109i128;
    println!("{} {} {} {} {}", a + b, a - b, a / b, a % b, a.wrapping_mul(b));
    println!("{} {} {} {}", a & b, a | b, a ^ b, !a);
    println!("{} {} {} {}", b >> 3, b >> 64, b >> 127, a << 20);
    println!("{} {}", (b as u128) >> 100, (b as u128) >> 0);
    println!("{} {} {} {}", a < b, a > b, a <= a, a == b);
    println!("{:?} {:?}", i128::MAX.checked_add(1), i128::MAX.checked_add(-1));
    println!("{:?} {:?}", i128::MIN.checked_sub(1), 0u128.checked_sub(1));
    println!("{:?} {:?}", i128::MIN.checked_mul(-1), (i128::MIN / 2).checked_mul(2));
    println!("{:?} {:?} {:?}", (1u128 << 64).checked_mul(1 << 64), (1u128 << 64).checked_mul((1 << 64) - 1), u128::MAX.checked_mul(1));
    println!("{:?} {:?} {:?}", (1i128 << 64).checked_mul(1 << 63), (1i128 << 64).checked_mul(-(1 << 63)), (-7i128).checked_mul(0));
    println!("{:?} {:?}", i128::MIN.wrapping_neg(), i128::MIN.checked_div(-1));
    println!("{} {} {} {}", a as i64, a as u8, b as i32, b as u64);
    println!("{} {} {}", -5i32 as i128, -5i32 as u128, 5u8 as i128);
    println!("{} {} {}", 'x' as u128, true as i128, 250u8 as i8 as u128);
    println!("{} {} {}", a as f64, b as f32, u128::MAX as f32);
    println!("{} {} {} {}", 1e30f64 as i128, -1e300f64 as i128, f64::NAN as u128, 1e39f64 as u128);
    println!("{} {}", 3.9e20f32 as u128, -1.0f64 as u128);
    println!("{} {} {}", a.count_ones(), a.leading_zeros(), (1i128 << 77).trailing_zeros());
    println!("{} {} {}", 0u128.leading_zeros(), 0u128.trailing_zeros(), 1u8.leading_zeros());
    println!("{} {}", 0i16.trailing_zeros(), (-1i8).count_ones());
    println!("{} {}", MASK.rotate_left(20), MASK.rotate_right(3));
    println!("{} {}", 3u128.pow(80), 2i128.pow(100));
    let p = Pair { small: 3, wide: -4 };
    let q = Pair { small: 3, wide: 1 << 70 };
    println!("{:?} {:?} {}", p, p < q, std::mem::size_of::<Pair>());
    println!("{:?}", Some(q.wide + 1));
    let mut v = [5i128, -3, 1 << 80];
    v[1] += 10; v[2] >>= 78u8; v[0] <<= 100i128; v[0] -= 1; v[1] *= -1;
    println!("{:?}", v);
    println!("{}", 1i32 << 3u128);
    let mut total = 0u128;
    for i in 0..10u128 { total += i * i; }
    for i in (0..=3i128).rev() { total = total * 10 + i as u128; }
    println!("{}", total);
    println!("{}", concat!(340282366920938463463374607431768211455, "!"));
}
