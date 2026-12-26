/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* a function's own `impl A` is, inside it, the type that it says */
#![feature(type_alias_impl_trait)]

trait Get {
    fn get(&mut self) -> u32;
}

impl Get for () {
    fn get(&mut self) -> u32 {
        0
    }
}

impl<T: Get> Get for &mut T {
    fn get(&mut self) -> u32 {
        T::get(self) + 1
    }
}

/* the method is the bound's, though the type is not known yet */
fn deeper(n: usize, m: &mut ()) -> impl Get + use<'_> {
    if n > 0 {
        let mut inner = deeper(n - 1, m);
        println!("inner {}", inner.get());
    }
    m
}

/* its parts are taken before it is said */
fn pair(again: bool) -> impl Copy + std::fmt::Debug {
    if again {
        let (mut x, mut y) = pair(false);
        x = 42u32;
        y = "foo";
        println!("{x} {y}");
    }
    (1, "one")
}

type Shape = impl std::fmt::Debug;

#[define_opaque(Shape)]
fn shape(given: Option<Shape>) -> Shape {
    match given {
        Some((a, b)) => (a + 1, b),
        None => (1u8, 'x'),
    }
}

fn local() -> u32 {
    type Number = impl Copy + Into<u32>;
    let n: Number = 7u16;
    n.into()
}

trait Maker {
    fn make(&self) -> impl Iterator<Item = u32>;
}

struct Three;

impl Maker for Three {
    fn make(&self) -> impl Iterator<Item = u32> {
        0..3
    }
}

fn main() {
    println!("{}", deeper(1, &mut ()).get());
    println!("{:?}", pair(true));
    println!("{:?}", shape(Some(shape(None))));
    println!("{}", local());
    println!("{}", Three.make().sum::<u32>());
}
