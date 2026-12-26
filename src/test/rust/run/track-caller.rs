/* rust-run-needs: core
   #[track_caller]: where a call is, of a name, a pointer and an object
   (reference.attributes.codegen.track_caller) */
use std::panic::Location;
#[track_caller]
fn f(x: u32) -> &'static Location<'static> { let _ = x; g() }
#[track_caller]
fn g() -> &'static Location<'static> { Location::caller() }
fn h() -> &'static Location<'static> { Location::caller() }
trait T { #[track_caller] fn m(&self) -> u32; fn n(&self) -> u32; }
struct A;
impl T for A { fn m(&self) -> u32 { Location::caller().line() } #[track_caller] fn n(&self) -> u32 { Location::caller().line() } }
fn show(at: &Location) { println!("{}:{}", at.line(), at.column()); }
fn main() {
    println!("{:?}", f(1).line());
    show(g());
    show(h());
    let p: fn(u32) -> &'static Location<'static> = f;
    show(p(1));
    let d: &dyn T = &A;
    println!("{} {}", d.m(), d.n());
    println!("{} {}", A.m(), A.n());
    println!("{:?}", [1u32].iter().map(|x| f(*x).line()).collect::<Vec<_>>());
    const C: &Location<'static> = Location::caller();
    show(C);
}
