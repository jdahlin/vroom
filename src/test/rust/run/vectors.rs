/* repr(simd) and what core::intrinsics::simd does with it, in a constant too. */
/* rust-run-needs: newer std */
#![feature(repr_simd, core_intrinsics)]
#![allow(internal_features)]
use std::intrinsics::simd::*;
use std::mem::{align_of, size_of, transmute};

#[derive(Clone, Copy)]
#[repr(simd)]
struct V<T, const N: usize>([T; N]);

#[derive(Clone, Copy)]
#[repr(simd, packed)]
struct P<T, const N: usize>([T; N]);

impl<T: Copy, const N: usize> V<T, N> {
    const fn all(self) -> [T; N] {
        unsafe { *(&raw const self as *const [T; N]) }
    }
}

const SUM: [i32; 4] = unsafe { simd_add(V([1, 2, 3, 4]), V([10, 20, 30, i32::MAX])).all() };
const DOWN: [f32; 2] = unsafe { simd_floor(V([1.5, -1.5])).all() };

fn main() {
    println!("{} {}", size_of::<V<u8, 3>>(), align_of::<V<u8, 3>>());
    println!("{} {}", size_of::<P<u16, 3>>(), align_of::<P<u16, 3>>());
    println!("{SUM:?} {DOWN:?}");
    let x = V([7i8, -128, 100, -1]);
    let y = V([2i8, 1, 100, 3]);
    unsafe {
        println!("{:?} {:?}", simd_sub(x, y).all(), simd_div(x, y).all());
        println!("{:?} {:?}", simd_saturating_add(x, y).all(), simd_saturating_sub(x, y).all());
        println!("{:?} {:?}", simd_shr(x, V([2i8, 1, 4, 7])).all(), simd_neg(y).all());
        let less: V<i8, 4> = simd_lt(x, y);
        println!("{:?} {:?}", less.all(), simd_select(less, x, y).all());
        println!("{} {}", simd_bitmask::<_, u8>(less), simd_bitmask::<_, [u8; 1]>(less)[0]);
        println!("{:?}", simd_select_bitmask(5u8, x, y).all());
        println!("{:?}", simd_cast::<_, V<u32, 4>>(x).all());
        println!("{:?}", simd_as::<V<f32, 3>, V<u8, 3>>(V([-1.0, 3.9, 1e9])).all());
        const PICKED: V<u32, 3> = V([6, 0, 3]);
        println!("{:?}", simd_shuffle::<_, _, V<i8, 3>>(x, y, PICKED).all());
        println!("{} {}", simd_reduce_max::<_, i8>(x), simd_reduce_xor::<_, i8>(x));
        println!("{}", simd_reduce_add_ordered(V([0.5f64, 2.0]), 1.0));
        println!("{} {}", simd_reduce_any(less), simd_reduce_all(less));
        println!("{:?}", simd_fma(V([1.5f64, 2.0]), V([2.0, 3.0]), V([1.0, 1.0])).all());
        println!("{:?}", simd_funnel_shl(V([1u8, 0x81]), V([0x80u8, 0x40]), V([1u8, 0])).all());
        println!("{:?}", simd_funnel_shr(V([1u8, 0x81]), V([0x80u8, 0x40]), V([1u8, 0])).all());
        println!("{:?}", simd_ctpop(V([u128::MAX, 5])).all());

        let mut memory = [1u16, 2, 3, 4];
        let at = memory.as_mut_ptr();
        let mask = V([0i16, -1]);
        println!("{:?}", simd_gather(V([8u16, 9]), V([at, at.add(3)]), mask).all());
        simd_scatter(V([50u16, 60]), V([at, at.add(1)]), mask);
        println!("{memory:?}");
        let changed: V<i8, 4> = simd_insert(x, 2, 55i8);
        println!("{} {}", simd_extract::<_, i8>(changed, 2), simd_extract_dyn::<_, i8>(changed, 3));
        println!("{:?}", transmute::<V<u8, 4>, [u8; 4]>(simd_splat(9u8)));
    }
}
