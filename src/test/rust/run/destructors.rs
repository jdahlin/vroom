struct D(i32);
impl Drop for D { fn drop(&mut self) { println!("drop {}", self.0); } }
impl D { fn new(n: i32) -> D { D(n) } }
fn f(n: i32) -> Option<i32> {
    let _a = D(n);
    let mut b = D::new(n + 1);
    if n == 5 { return Some(n); }
    let x = if n == 6 { None? } else { 3 };
    for i in 0..4 {
        let _c = D(100 + i);
        if i == 1 { continue; }
        if i == 2 { break; }
        println!("in {}", i);
    }
    b.0 += 10;
    { let _d = D(7); }
    Some(b.0 + x)
}
fn main() { println!("{:?}", f(1)); println!("{:?}", f(5)); println!("{:?}", f(6)); }
