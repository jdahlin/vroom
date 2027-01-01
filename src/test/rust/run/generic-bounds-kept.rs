/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
//! Self::SIZE in a trait's signature, `B: Unsize<[u8]>` as the coercion, and
//! an UnsafeCell that is covariant.
#![feature(generic_const_exprs, unsize, covariant_unsafe_cell)]
#![allow(incomplete_features)]
use std::cell::CovariantUnsafeCell;
use std::marker::Unsize;

trait Bytes {
    const SIZE: usize;
    fn to_bytes(&self) -> [u8; Self::SIZE];
    fn filled(&self, with: [u8; Self::SIZE]) -> usize;
}

impl Bytes for u16 {
    const SIZE: usize = 2;
    fn to_bytes(&self) -> [u8; Self::SIZE] {
        self.to_be_bytes()
    }
    fn filled(&self, with: [u8; Self::SIZE]) -> usize {
        with.len()
    }
}

impl Bytes for u32 {
    const SIZE: usize = 4;
    fn to_bytes(&self) -> [u8; Self::SIZE] {
        self.to_be_bytes()
    }
    fn filled(&self, with: [u8; Self::SIZE]) -> usize {
        with.len()
    }
}

fn sum<B: Unsize<[u8]>>(of: &B) -> (usize, u32) {
    let all: &[u8] = of;
    let mut total = 0;
    for &b in all {
        total += u32::from(b);
    }
    (all.len(), total)
}

fn boxed<B: Unsize<[u8]>>(of: Box<B>) -> usize {
    let all: Box<[u8]> = of;
    all.len()
}

fn shorter<'short, 'long: 'short>(
    x: CovariantUnsafeCell<&'long u8>,
) -> CovariantUnsafeCell<&'short u8> {
    x
}

fn main() {
    shorter(CovariantUnsafeCell::new(&1));
    println!("{:?} {:?}", 0x102u16.to_bytes(), 0x1020304u32.to_bytes());
    println!("{} {}", 1u16.filled([0; 2]), 1u32.filled([0; 4]));
    println!("{:?} {:?}", sum(&[1u8, 2, 3]), sum(&[9u8; 20]));
    println!("{}", boxed(Box::new([0u8; 7])));
}
