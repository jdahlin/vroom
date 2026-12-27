/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* Arguments behind a variant's name, functions' names that are joined to a
   pointer, the address of a trait object's method, a static's `&mut`,
   and the type that nothing says of what `?` leaves. */
use std::fmt::Display;
use std::ops::Index;

#[derive(Debug, PartialEq)]
enum Either<A, B> { Left(A), Right { b: B }, Neither }

fn one() -> i32 { 1 }
fn two() -> i32 { 2 }
struct Calls;
impl Index<fn() -> i32> for Calls {
    type Output = i32;
    fn index(&self, f: fn() -> i32) -> &i32 { if f() == 1 { &10 } else { &20 } }
}
trait Speaks { fn says(&self, n: u8) -> String; fn boxed(self: Box<Self>) -> u8; }
struct Dog(u8);
impl Speaks for Dog {
    fn says(&self, n: u8) -> String { format!("dog {} {n}", self.0) }
    fn boxed(self: Box<Self>) -> u8 { self.0 }
}
static mut WORDS: &'static mut [&'static str] = &mut ["a", "b"];
static mut NESTED: (u8, Option<&mut [u8; 3]>) = (1, Some(&mut [1, 2, 3]));



fn refused(b: bool) -> Result<u8, ()> {
    if b { Err(())?; }
    Ok(1)
}
fn takes<T>(_: [T; 2]) -> usize { std::mem::size_of::<T>() }

fn main() {
    let a = Either::Left::<u8, u16>(1);
    let b = Either::Right::<u8, u16> { b: 2 };
    let c = Either::Neither::<u8, u16>;
    println!("{a:?} {b:?} {c:?} {}", matches!(c, Either::Neither::<u8, u16>));
    println!("{:?}", None::<&str>);

    let both: [_; 2] = [one, two];
    println!("{} {} {}", both[0]() + both[1](), takes([one, two]), Calls[one] + Calls[two]);
    let picked = if both.len() == 2 { two } else { one };
    println!("{}", picked());

    let says = <dyn Speaks>::says;
    let other: for<'a> fn(&'a (dyn Speaks + 'static), u8) -> String = <dyn Speaks as Speaks>::says;
    println!("{} {} {}", says(&Dog(1), 2), other(&Dog(3), 4), <dyn Speaks>::boxed(Box::new(Dog(5))));
    let show: for<'a, 'b, 'c> fn(&'a (dyn Display + 'static), &'b mut std::fmt::Formatter<'c>) -> std::fmt::Result = Display::fmt;
    println!("{}", show as usize != 0);

    unsafe {
        let words = &raw mut WORDS;
        (*words)[1] = "c";
        let nested = &raw mut NESTED;
        if let Some(n) = &mut (*nested).1 { n[0] += 7; }
        println!("{:?} {:?}", *words, *nested);
    }

    println!("{:?} {:?}", refused(true), refused(false));
    std::env::set_var("VCC_RUST_TEST", "set");
    println!("{:?}", std::env::var("VCC_RUST_TEST"));
}
