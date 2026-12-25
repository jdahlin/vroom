/* What a `super let` binds, and the temporaries of its value, live as long as
   the value of the block. */
/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
#![feature(super_let)]
struct D(u32); impl Drop for D { fn drop(&mut self) { println!("drop {}", self.0) } }
fn p(n: u32) { println!("push {n}") }
fn f<T>(_: D, x: T) -> T { x }
fn main() {
    (if let _ = { super let _x = D(1); } { p(0) }, p(2)); println!("-");
    (if let true = { super let _x = D(0); false } {} else { p(1) }, p(2)); println!("-");
    (std::pin::pin!((std::pin::pin!({ &D(1) as *const D }), drop(D(2)))), drop(D(3))); println!("-");
    ({ super let _ = { super let _ = { &D(1) as *const D }; drop(D(2)) }; drop(D(3)) }, drop(D(4))); println!("-");
    { let _ = std::pin::pin!({ &D(2) as *const D }); drop(D(1)); } println!("-");
    { let _ = { super let _ = { &D(2) as *const D }; }; drop(D(1)); } println!("-");
    { let _v = f(D(2), &{ &raw const *&D(1) }); drop(D(3)); } println!("-");
    { let _v = f(D(2), { super let v = &{ &raw const *&D(1) }; v }); drop(D(3)); } println!("-");
    { let _v = f(D(1), &&raw const *&D(2)); drop(D(3)); } println!("-");
    { let _v = f(D(1), { super let v = &&raw const *&D(2); v }); drop(D(3)); } println!("-");
    { let _v = &{ &raw const *&D(2) }; drop(D(1)); } println!("-");
    { let _v = { super let v = &{ &raw const *&D(2) }; v }; drop(D(1)); } println!("-");
}
