// what a closure would take more of than Rust does is refused
struct D(u8);
impl Drop for D { fn drop(&mut self) {} }
struct P { a: D, b: D, n: u8 }
fn main() {
    let t = (D(1), D(2));
    let f = move || { let (_a, _) = t; };
    let p = P { a: D(1), b: D(2), n: 3 };
    let g = || P { a: D(4), ..p };
    let u = (D(1), D(2));
    let h = || { let (_a, _b) = u; };
}
