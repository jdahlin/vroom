/* rust-run-needs: std */
/* impl Trait<Name: Bounds>, as a result and as a parameter */
use std::ops::Add;

trait Maker {
    type Made;
    fn made(self) -> Self::Made;
}

struct Numbers;
impl Maker for Numbers {
    type Made = std::ops::Range<u8>;
    fn made(self) -> Self::Made {
        0..10
    }
}

fn is_static<T: 'static>(_: T) {}

fn lasting() -> impl Maker<Made: 'static> {
    Numbers
}

fn summed() -> impl Maker<Made: Clone + Iterator<Item: Add<u8, Output: Into<u32>>>> {
    Numbers
}

fn total(of: impl Maker<Made: IntoIterator<Item: Into<u32>>>) -> u32 {
    let mut sum = 0;
    for x in of.made() {
        sum += x.into();
    }
    sum
}

/* (one in the bounds of the other) */
fn nested(of: impl Maker<Made = impl Clone + IntoIterator<Item: Into<u32> + Copy>>) -> u32 {
    let made = of.made();
    let mut sum = 0;
    for x in made.clone() {
        sum += x.into();
    }
    for x in made {
        sum += x.into();
    }
    sum
}

trait Parser
where
    <Self as Parser>::State: Default + std::fmt::Debug,
{
    type State;
    fn go(&self, state: Self::State) {
        println!("{state:?}");
    }
}
impl Parser for () {
    type State = u8;
}

fn parser() -> impl Parser {}

fn start<T: Parser>(t: &T) -> T::State {
    t.go(Default::default());
    T::State::default()
}

fn main() {
    is_static(lasting().made());
    let mut sum = 0u32;
    for x in summed().made().clone() {
        sum += (x + 1u8).into();
    }
    println!("{sum} {} {}", total(Numbers), nested(Numbers));
    println!("{:?}", start(&parser()));
}
