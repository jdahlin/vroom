/* Names of functions as types: each instance and each trait's own is one, and a
   pointer is printed as an address. */
/* rust-run-needs: newer std */
fn call<F: Fn() -> usize>(f: F) -> usize { f() }
struct A; struct B; trait N { fn n() -> usize; } impl N for A { fn n()->usize{1} } impl N for B { fn n()->usize{2} }
impl A { fn k()->usize{3} } impl B { fn k()->usize{4} }
fn main() {
    let text = format!("{:?} {:p}", main as fn(), main as fn());
    println!("{}", text.split(" ").all(|t| t.starts_with("0x")));
    println!("{}", std::any::type_name::<Vec<&str>>());
    println!("{}", std::any::type_name::<Box<dyn Fn(u8) -> bool>>()); use std::mem::size_of; println!("{} {}", call(size_of::<u8>), call(size_of::<u16>)); println!("{} {} {} {}", call(A::n), call(B::n), call(A::k), call(B::k)); }
