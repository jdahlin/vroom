/* rust-run-needs: core */
use std::num::{NonZeroU32, Wrapping, ParseIntError};
use std::convert::TryFrom;
fn parse(s: &str) -> Result<i32, ParseIntError> { s.parse::<i32>() }
fn main() {
    println!("{} {} {} {}", 40u32.leading_zeros(), 40u8.trailing_zeros(), 0u16.leading_zeros(), (-1i64).count_ones());
    println!("{} {} {}", 0x12u8.rotate_left(4), 0x1234u16.swap_bytes(), 1u32.reverse_bits());
    println!("{:?} {:?} {:?}", 250u8.checked_add(5), 250u8.checked_add(6), i32::MIN.checked_neg());
    println!("{:?} {:?} {:?}", 250u8.overflowing_add(6), i8::MIN.overflowing_sub(1), 100i8.overflowing_mul(2));
    println!("{} {} {} {}", 250u8.saturating_add(9), (-100i8).saturating_sub(100), 3u8.saturating_sub(5), 100i8.saturating_mul(-2));
    println!("{} {} {}", 200u8.wrapping_add(100), i32::MIN.wrapping_abs(), 7u32.wrapping_shl(33));
    println!("{} {} {:?}", 3i32.pow(5), 2u64.pow(40), 10u8.checked_pow(3));
    println!("{} {} {} {}", (-7i32).rem_euclid(3), (-7i32).div_euclid(3), 7i32.div_euclid(-3), (-7i32) % 3);
    println!("{} {} {}", (-5i32).abs(), (-5i32).signum(), 5u32.is_power_of_two());
    println!("{} {:?}", 5u32.next_power_of_two(), 200u8.checked_next_power_of_two());
    println!("{:?} {:?}", 0x12345678u32.to_be_bytes(), 0x1234u16.to_le_bytes());
    println!("{} {}", u32::from_be_bytes([1, 2, 3, 4]), u64::from_le_bytes([1, 0, 0, 0, 0, 0, 0, 2]));
    println!("{:?} {:?} {:?}", parse("42"), parse("-17"), parse("+8"));
    println!("{} {} {}", parse("").is_err(), parse("4x").is_err(), parse("99999999999").is_err());
    println!("{:?} {:?}", i64::from_str_radix("-ff", 16), u8::from_str_radix("101", 2));
    println!("{:?} {:?}", u8::try_from(300i32).is_err(), u8::try_from(200i32));
    println!("{} {}", u64::from(7u32), i32::from(-3i8));
    let n = NonZeroU32::new(5).unwrap();
    println!("{} {}", n.get(), NonZeroU32::new(0).is_none());
    println!("{}", std::mem::size_of::<Option<NonZeroU32>>());
    let w = Wrapping(250u8) + Wrapping(10);
    println!("{}", w.0);
    println!("{} {} {}", 1.5f64.to_bits(), f32::from_bits(0x40490fdb), f64::NAN.is_nan());
    println!("{} {} {}", 1.0f64.max(2.0), 1.0f64.min(f64::NAN), (-0.0f64).is_sign_negative());
    println!("{} {}", 180.0f64.to_radians(), 1.0f64.to_degrees());
    println!("{:?} {:?}", 1.0f64.partial_cmp(&2.0), 3.0f32.is_normal());
    println!("{} {}", i32::MAX, u128::MAX);
    println!("{} {}", std::f64::consts::PI, std::i32::MAX);
    println!("{} {}", (1u128 << 100).leading_zeros(), 5i128.pow(30));
    println!("{:?} {:?}", "3.25".parse::<f64>(), "1e10".parse::<f64>());
    println!("{:?} {:?}", "-0.1".parse::<f64>(), "2.5".parse::<f32>());
    println!("{:?} {:?}", "true".parse::<bool>(), "x".parse::<char>());
    println!("{}", (1..=20u64).product::<u64>());
}
