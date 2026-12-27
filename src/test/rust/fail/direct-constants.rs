// min_generic_const_args: a type's constant is part of it, or is in a `const {}`
#![feature(min_generic_const_args, adt_const_params)]
#![allow(incomplete_features)]

struct Sized<const N: usize>;
struct Pair<const P: (u8, bool)>;

type const THREE: usize = 3;
type const WRONG: usize = 1_i32;
type const COMPLEX: usize = 1 + 2;

type A = Sized<THREE>;
type B = Sized<{ 1 + 1 }>;
type C = Sized<{ const { 1 + 1 } }>;
type D<const N: usize> = [u8; const { N }];
type E = [u8; 2 * 2];
type F = Pair<{ (1, true) }>;

fn main() {
    let _: Sized<true>;
}
