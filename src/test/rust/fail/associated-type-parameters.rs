trait Family {
    type Of<T>;
    fn new<T>(value: T) -> Self::Of<T>;
}
struct Lists;
impl Family for Lists {
    type Of<T> = [T; 1];
    fn new<T>(value: T) -> [T; 1] { [value] }
}
fn none<F: Family>(_: F::Of) {}
fn other<F: Family>() -> F::Of<u8> { F::new('a') }
fn is<F: Family<Of<u8> = u8>>() {}
fn main() {
    let _a: <Lists as Family>::Of<u8, u16> = [1];
    is::<Lists>();
}
