// Constants of generic impls are evaluated for each use.
struct S<const N: u8>;

impl<const N: u8> S<N> {
    const SMALL: () = assert!(N < 5);
    const SUM: (u8, u8) = (N + 200, 1);
    fn check() {
        let _ = Self::SMALL;
    }
}

struct C<T>(T);

impl<T> C<T> {
    const A: (u32, u32) = (Self::B.0, 1);
    const B: (u32, u32) = (Self::A.0, 1);
}

fn main() {
    S::<3>::check();
    S::<7>::check();
    println!("{:?}", S::<50>::SUM);
    println!("{:?}", S::<100>::SUM);
    println!("{:?}", C::<u8>::A);
}
