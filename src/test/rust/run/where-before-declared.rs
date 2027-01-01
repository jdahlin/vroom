/* what a `where` clause says an associated type's own associated type is goes
   before what the trait that declares it says */
trait Steps {
    type Item;
    fn step(&mut self) -> Self::Item;
}

trait IntoSteps {
    type Item;
    type Into: Steps<Item = Self::Item>;
    fn into_steps(self) -> Self::Into;
}

fn twice<S: Steps<Item = u8>>(mut s: S) -> u8 {
    s.step() + s.step()
}

fn sum<I>(from: I) -> u8
where
    I: IntoSteps,
    I::Into: Steps<Item = u8>,
{
    let mut steps = from.into_steps();
    let first: u8 = steps.step();
    first + twice::<I::Into>(steps)
}

/* (without one it is the declared one) */
fn first<I: IntoSteps>(from: I) -> I::Item {
    from.into_steps().step()
}

struct Count(u8);

impl Steps for Count {
    type Item = u8;
    fn step(&mut self) -> u8 {
        self.0 += 1;
        self.0
    }
}

impl IntoSteps for u8 {
    type Item = u8;
    type Into = Count;
    fn into_steps(self) -> Count {
        Count(self)
    }
}

fn main() {
    println!("{} {}", sum(4u8), first(9u8));
}
