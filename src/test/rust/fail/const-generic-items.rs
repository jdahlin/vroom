/* const parameters: what an item may say of them */
struct AsType<const N: usize> {
    x: N,
}
struct Computed<const N: usize> {
    x: [u8; N + 1],
}
struct Text<const S: &'static str>;
struct Floating<const S: f32>;
struct Plain;
impl<const N: usize> Plain {
    fn a() {}
}
fn mixed<const N: f64>() {}
fn main() {}
