// Literals that no 128-bit type has, and matches that miss values of one.
fn sign(x: i128) -> i32 {
    match x {
        i128::MIN..=-1 => -1,
        1..=i128::MAX => 1,
    }
}

fn size(x: u128) -> i32 {
    match x {
        0..=0xffff_ffff_ffff_ffff => 1,
        0x1_0000_0000_0000_0001..=u128::MAX => 2,
    }
}

fn main() {
    let a: i128 = 170141183460469231731687303715884105728;
    let b: i128 = -170141183460469231731687303715884105728;
}
