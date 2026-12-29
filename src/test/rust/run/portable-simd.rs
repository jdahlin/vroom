/* rust-run-needs: newer std */
/* core::simd and std::simd from the library itself */
#![feature(portable_simd, f16)]
use std::simd::prelude::*;
use std::simd::{f16x4, num::SimdUint, simd_swizzle, StdFloat};

/* (its value is found where impls are compared) */
struct Outer;
impl std::simd::Swizzle<{ [2, 0].len() }> for Outer {
    const INDEX: [usize; 2] = [3, 0];
}

#[inline(never)]
fn dot(a: &[f32], b: &[f32]) -> f32 {
    let mut sum = f32x4::splat(0.0);
    for (x, y) in a.chunks_exact(4).zip(b.chunks_exact(4)) {
        sum += f32x4::from_slice(x) * f32x4::from_slice(y);
    }
    sum.reduce_sum()
}

#[inline(never)]
fn lines(text: &[u8]) -> u32 {
    let mut chunks = text.chunks_exact(16);
    let mut count = 0;
    for c in &mut chunks {
        let ends = u8x16::from_slice(c).simd_eq(u8x16::splat(b'\n'));
        count += ends.to_bitmask().count_ones();
    }
    count + chunks.remainder().iter().filter(|c| **c == b'\n').count() as u32
}

const SQUARES: i32x4 = {
    let mut lanes = [0; 4];
    let mut i = 0;
    while i < 4 {
        lanes[i] = (i * i) as i32;
        i += 1;
    }
    i32x4::from_array(lanes)
};

fn main() {
    let numbers: Vec<f32> = (0..32).map(|n| n as f32 / 2.0).collect();
    println!("{}", dot(&numbers, &numbers));
    println!("{}", lines(b"a\nbc\n\n0123456789abcdef\n0123456789abcdefg\nlast"));

    let a = i32x4::from_array([5, -3, 7, i32::MAX]);
    println!("{:?} {:?}", a + SQUARES, a.saturating_add(i32x4::splat(1)));
    println!("{:?} {:?}", a.simd_gt(SQUARES), a.simd_gt(SQUARES).select(a, SQUARES));
    println!("{:?} {:?}", simd_swizzle!(a, [3, 2, 1, 0]), simd_swizzle!(a, SQUARES, [0, 4, 1, 5]));
    println!("{:?} {:?}", <Outer as std::simd::Swizzle<2>>::swizzle(a), a.reverse());
    println!("{} {} {}", a.reduce_min(), a.reduce_xor(), a.abs().reduce_max());
    println!("{:?}", a.cast::<f64>() / f64x4::splat(2.0));

    let halves = f16x4::from_array([0.5, 1.0, 1.5, -2.0]);
    println!("{:?} {}", halves * halves + halves, halves.reduce_sum());
    println!("{:?}", f64x2::from_array([2.0, 9.0]).sqrt().mul_add(f64x2::splat(2.0), f64x2::splat(1.0)));
    println!("{:?}", u8x8::from_array([1, 2, 4, 8, 16, 32, 64, 128]).reverse_bits().leading_zeros());

    /* lanes that no register has, and an odd number of them */
    let odd = Simd::<u16, 3>::from_array([1, 2, 3]);
    println!("{:?} {}", odd << Simd::splat(3), std::mem::size_of_val(&odd));
    let at = Simd::<usize, 4>::from_array([6, 100, 0, 2]);
    println!("{:?}", Simd::gather_or(&[10, 11, 12, 13, 14, 15, 16], at, Simd::splat(-1)));
    println!("{:?}", i64x2::load_or_default(&[9]));
    println!("{:?}", u32x4::from_ne_bytes(u8x16::splat(1)));
    let (before, whole, after) = [1u8; 40].as_simd::<16>();
    println!("{}", before.len() + 16 * whole.len() + after.len());
}
