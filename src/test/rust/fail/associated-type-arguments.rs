trait Family {
    type Of<T>;
    fn new<T>(value: T) -> Self::Of<T>;
}
fn other<F: Family>() -> F::Of<u8> { F::new('a') }
fn main() {}
