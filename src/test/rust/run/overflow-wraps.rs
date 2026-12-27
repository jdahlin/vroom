/* rust-run-level: 123 */
// in a release build overflow wraps, in a closure as in a function
fn next(x: u8) -> u8 {
    x + 1
}
fn main() {
    let mut n = 0u8;
    while n < 255 {
        n = next(n);
    }
    let add = |x: u8| x + 1;
    let nested = |x: u8| (|y: u8| y * 2)(x) + 3;
    println!("{} {} {}", next(n), add(n), nested(n));
}
