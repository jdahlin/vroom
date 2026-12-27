/* 128-bit literals out of range, and values no pattern covers */
const PAST: i128 = i128::MIN / -1;
fn main() {
    let a: i128 = 170141183460469231731687303715884105728;
    let b = -170141183460469231731687303715884105728i128;
    match 1u128 {
        0..=5 => {}
        7..=u128::MAX => {}
    }
}
