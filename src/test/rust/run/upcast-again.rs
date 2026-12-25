/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
use std::any::Any;
use std::fmt::Debug;

/* a supertrait twice, with other arguments: the object has a table for each
   (reference.type-coercions.trait-upcasting) */

trait Gives<T> {
    fn give(&self) -> T;
}

trait Middle: Gives<u8> {}

trait Both: Middle + Gives<u16> + Debug + Any {}

#[derive(Debug)]
struct Pair(u8, u16);

impl Gives<u8> for Pair {
    fn give(&self) -> u8 {
        self.0
    }
}
impl Gives<u16> for Pair {
    fn give(&self) -> u16 {
        self.1
    }
}
impl Middle for Pair {}
impl Both for Pair {}

fn small(of: &dyn Gives<u8>) -> u8 {
    of.give()
}
fn large(of: &dyn Gives<u16>) -> u16 {
    of.give()
}

trait Base<T> {
    fn base(&self, of: T) -> String;
}
impl<T: Debug, U> Base<T> for Option<U> {
    fn base(&self, of: T) -> String {
        format!("{:?} {}", of, self.is_some())
    }
}
trait Of<T, U>: Base<T> + Base<U> {}
impl<T: Debug, U: Debug, V> Of<T, U> for Option<V> {}

/* ... and with other types of its own */
trait Turns<T> {
    type Out;
    fn turn(&self, of: T) -> Self::Out;
}
struct Turner;
impl Turns<u8> for Turner {
    type Out = u64;
    fn turn(&self, of: u8) -> u64 {
        u64::from(of) + 1
    }
}
impl Turns<u16> for Turner {
    type Out = String;
    fn turn(&self, of: u16) -> String {
        format!("<{of}>")
    }
}
trait TurnsBoth: Turns<u8, Out = u64> + Turns<u16, Out = String> {}
impl TurnsBoth for Turner {}

fn main() {
    let boxed: Box<dyn Both> = Box::new(Pair(200, 50000));
    println!("{} {}", small(&*boxed), large(&*boxed));
    let as_u16: u16 = boxed.give();
    println!("{as_u16} {:?}", boxed);
    let any: Box<dyn Any> = boxed;
    println!("{:?}", any.downcast_ref::<Pair>());

    let of: &dyn Of<i32, &'static str> = &Some(1.5);
    let numbers: &dyn Base<i32> = of;
    let words: &dyn Base<&'static str> = of;
    println!("{} / {}", numbers.base(-3), words.base("w"));
    println!("{}", of.base(4));

    let turns: &dyn TurnsBoth = &Turner;
    println!("{} {}", turns.turn(3u8), turns.turn(4u16));
    let one: &dyn Turns<u16, Out = String> = turns;
    println!("{}", one.turn(5));
}
