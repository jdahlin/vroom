// a struct that ends in a type without a size has none either

struct Tail {
    a: u8,
    b: [u8],
}
fn in_option(x: Option<Tail>) {}
fn by_value(x: &Tail) {
    let y = *x;
}
fn address(x: *const Tail) -> usize {
    x as usize
}
fn main() {
    let f = in_option;
    let g = by_value;
    let h = address;
}
