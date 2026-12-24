// integers and floats: operators, casts and the methods core has for them

fn casts() {
    assert_eq!(-1i32 as u8, 255);
    assert_eq!(300i32 as u8, 44);
    assert_eq!(200u8 as i8, -56);
    assert_eq!(-1i8 as u32, 4294967295);
    assert_eq!(-1i8 as u8 as u32, 255);
    assert_eq!(u32::MAX as i64, 4294967295);
    assert_eq!(i64::MIN as i32, 0);
    assert_eq!('a' as u32 + 1, 98);
    assert_eq!(98u8 as char, 'b');
    assert_eq!(true as i32 + true as i32, 2);
    // a float saturates, and a NaN is 0
    assert_eq!(300.7f64 as u8, 255);
    assert_eq!(-5.5f64 as u8, 0);
    assert_eq!(-5.9f32 as i32, -5);
    assert_eq!(1e30f64 as i64, i64::MAX);
    assert_eq!(-1e30f64 as i64, i64::MIN);
    assert_eq!(f64::NAN as i32, 0);
    assert_eq!(f32::INFINITY as u64, u64::MAX);
    assert_eq!(1e19f64 as u64, 10000000000000000000);
    assert_eq!(u64::MAX as f64, 18446744073709551616.0);
    assert_eq!(7i32 as f32 / 2.0, 3.5);
}

fn operators() {
    assert_eq!(7 / 2, 3);
    assert_eq!(-7 / 2, -3);
    assert_eq!(-7 % 3, -1);
    assert_eq!((-7i32).rem_euclid(3), 2);
    assert_eq!((-7i32).div_euclid(3), -3);
    assert_eq!(1 + 2 * 3 - 4 / 2, 5);
    assert_eq!(!0u8, 255);
    assert_eq!(!5i16, -6);
    assert_eq!(!0xf0u8 & 0x3c, 0x0c);
    assert_eq!(1u8 << 7, 128);
    assert_eq!(-128i8 >> 3, -16);
    assert_eq!(0x80u8 >> 3, 16);
    assert_eq!(0b1010 ^ 0b0110, 0b1100);
    assert_eq!(1_000_000i64 * 1_000_000, 1_000_000_000_000);
    assert_eq!(7.5f64 % 2.0, 1.5);
    assert_eq!(-7.5f64 % 2.0, -1.5);
    assert_eq!(1e300f64 % 7.0, 1.0);
    assert_eq!(0.1f64 + 0.2, 0.30000000000000004);
    assert!(!(true & false) | false ^ true);
}

fn methods() {
    assert_eq!(250u8.wrapping_add(10), 4);
    assert_eq!(250u8.checked_add(10), None);
    assert_eq!(250u8.checked_add(5), Some(255));
    assert_eq!(250u8.saturating_add(10), 255);
    assert_eq!(i32::MIN.saturating_sub(1), i32::MIN);
    assert_eq!(i32::MAX.saturating_sub(-1), i32::MAX);
    assert_eq!(i32::MAX.overflowing_add(1), (i32::MIN, true));
    assert_eq!(i64::MAX.checked_mul(2), None);
    assert_eq!(u64::MAX.checked_mul(1), Some(u64::MAX));
    assert_eq!((-3i64).checked_mul(5), Some(-15));
    assert_eq!(i32::MIN.checked_div(-1), None);
    assert_eq!(9i32.checked_div(0), None);
    assert_eq!(3u32.pow(4), 81);
    assert_eq!(2i64.pow(62), 4611686018427387904);
    assert_eq!(10u8.checked_pow(3), None);
    assert_eq!((-5i32).abs(), 5);
    assert_eq!((-5i32).signum(), -1);
    assert_eq!(0xffu8.count_ones(), 8);
    assert_eq!((-1i16).count_ones(), 16);
    assert_eq!(1u32.leading_zeros(), 31);
    assert_eq!(0u8.leading_zeros(), 8);
    assert_eq!(40u64.trailing_zeros(), 3);
    assert_eq!(0x12345678u32.rotate_left(8), 0x34567812);
    assert_eq!(0x81u8.rotate_right(1), 0xc0);
    assert_eq!(17u32.next_power_of_two(), 32);
    assert!(64usize.is_power_of_two());
    assert_eq!(3u8.abs_diff(10), 7);
    assert_eq!(5.max(9) + 5.min(9), 14);
    assert_eq!(15.clamp(0, 10), 10);
    assert_eq!(u8::BITS + i64::BITS, 72);
}

fn floats() {
    assert_eq!(2.0f64.sqrt(), 1.4142135623730951);
    assert_eq!((-2.5f64).floor(), -3.0);
    assert_eq!((-2.5f64).ceil(), -2.0);
    assert_eq!((-2.5f64).round(), -3.0);
    assert_eq!(2.7f32.trunc(), 2.0);
    assert_eq!(1.5f64.powi(3), 3.375);
    assert_eq!(2.0f64.powi(-2), 0.25);
    assert_eq!(3.0f64.max(f64::NAN), 3.0);
    assert!(f64::NAN != f64::NAN);
    assert!(!(f64::NAN < 1.0) && !(f64::NAN >= 1.0));
    assert_eq!(1.0f64.to_bits(), 0x3ff0000000000000);
    assert_eq!(f32::from_bits(0x40490fdb), std::f32::consts::PI);
    assert!((0.0f64 / 0.0).is_nan() && (1.0f64 / 0.0).is_infinite());
    assert!((180.0f64.to_radians() - std::f64::consts::PI).abs() < 1e-15);
}

fn main() {
    casts();
    operators();
    methods();
    floats();
    println!("ok");
}
