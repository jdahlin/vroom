/* what is wrong with an f128 or f16 that no feature asks for */
fn sum(x: f128) -> f128 {
    x + 1.0f128
}

fn main() {
    let _ = 1f16;
    let _: f64 = sum(1.0);
}
