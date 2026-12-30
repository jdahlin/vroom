/* what only an instance of a repr(simd) type shows */
#![feature(repr_simd, rustc_attrs)]

#[repr(simd)]
struct Simd<T, const N: usize>([T; N]);
#[repr(simd)]
#[rustc_simd_monomorphize_lane_limit = "8"]
struct Few<const N: usize>([f32; N]);

fn many() {
    let _v = Few([1.0; 9]);
}
fn main() {
    let _v = (Simd([1u8; 3]), Few([1.0; 8]));
    many();
}
