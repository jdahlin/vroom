/* A temporary whose field alone is read is dropped, where an operand, a
   condition, a match or a `let` ... else has it. */
/* rust-run-needs: core */
struct D(u32); impl Drop for D { fn drop(&mut self) { println!("drop {}", self.0) } }
fn mk(n: u32) -> D { D(n) }
fn main() {
    let a = D(1).0; println!("a {a}");
    let b = mk(2).0; println!("b {b}");
    match D(3).0 { n => println!("c {n}") }
    match mk(4).0 { n => println!("d {n}") }
    match mk(5).0 { 5 => println!("e"), _ => {} }
    if let 6 = mk(6).0 { println!("f") }
    let 7 = mk(7).0 else { return }; println!("g");
}
