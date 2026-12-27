/* Variants are ordered by their discriminants, of any size: as what they are,
   not as an isize. */
use std::cmp::Ordering;

#[derive(PartialEq, Eq, PartialOrd, Ord, Clone, Copy, Debug)]
#[repr(i128)]
enum Signed {
    A = 5,
    B = -7,
    C = 1 << 100,
    D = -(1 << 100),
}

#[derive(PartialEq, Eq, PartialOrd, Ord, Clone, Copy, Debug)]
#[repr(u128)]
enum Unsigned {
    A = 5,
    B = u128::MAX,
    C = 1 << 100,
    D = 1 << 127,
}

#[derive(PartialEq, Eq, PartialOrd, Ord, Clone, Copy, Debug)]
#[repr(u64)]
enum Long {
    A(u8) = 5,
    B(u8) = u64::MAX,
    C = 1 << 63,
}

fn sorted<T: Ord + Copy, const N: usize>(mut all: [T; N]) -> [T; N] {
    for i in 0..N {
        for j in i + 1..N {
            if all[j].cmp(&all[i]) == Ordering::Less {
                let first = all[i];
                all[i] = all[j];
                all[j] = first;
            }
        }
    }
    all
}

fn main() {
    println!("{:?}", sorted([Signed::A, Signed::B, Signed::C, Signed::D]));
    println!("{:?}", sorted([Unsigned::A, Unsigned::B, Unsigned::C, Unsigned::D]));
    println!("{:?}", sorted([Long::B(3), Long::C, Long::A(9), Long::B(1), Long::A(2)]));
    println!("{:?}", Signed::A.partial_cmp(&Signed::A));
    println!("{}", Long::C > Long::A(255));
}
