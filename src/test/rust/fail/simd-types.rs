/* what a repr(simd) type may be made of */
#![feature(repr_simd)]

#[repr(simd)]
struct Empty;
#[repr(simd)]
struct None([f32; 0]);
#[repr(simd)]
struct Mixed(i64, f64);
#[repr(simd)]
struct Two([i32; 2], [i32; 2]);
#[repr(simd)]
struct OfText([&'static str; 2]);
#[repr(simd)]
struct Many([f32; 65536]);
#[repr(simd)]
struct Good([u8; 7]);

fn main() {}
