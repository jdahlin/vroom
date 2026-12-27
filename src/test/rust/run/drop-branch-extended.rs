/* A temporary in a branch that lives as long as the `let` around it. */
/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
struct D(u32); impl Drop for D { fn drop(&mut self) { println!("drop {}", self.0) } }
fn id(n: u32) -> bool { println!("? {n}"); n % 2 == 0 }
fn main() {
    for i in 0..4 {
        let x = if id(i) { &D(1) } else if id(i / 2) { &D(2) } else { &*std::hint::black_box(&D(3)).clone_it() };
        println!("x {}", x.0);
        let y = match i { 0 => &D(10), 1 => { let _z = D(12); &D(11) } 2 => &D(i + 20), _ => { if id(4) { &D(40) } else { &D(50) } } };
        println!("y {}", y.0);
    }
    let _ = std::panic::catch_unwind(|| { let _x = (if id(2) { &D(1) } else { &D(2) }, if id(1) { &D(3) } else { let _q = D(5); panic!() }); });
    let z = if id(3) { Some(&D(8)) } else { None }; println!("{}", z.is_none());
}
trait C { fn clone_it(&self) -> &'static D; } impl C for D { fn clone_it(&self) -> &'static D { Box::leak(Box::new(D(99))) } }
