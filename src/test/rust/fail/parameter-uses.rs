/* a T has only what its bounds say, whatever type it is here */
trait A {
    fn name(&self) -> i32;
}
struct S(i32);
impl A for S {
    fn name(&self) -> i32 {
        self.0
    }
}
impl S {
    fn own(&self) -> i32 {
        self.0
    }
}

fn no_bound<T>(x: T) -> i32 {
    x.name()
}
fn own<T: A>(x: T) -> i32 {
    x.own()
}
fn made<T: A>() -> T {
    S(1)
}
fn field<T: A>(x: T) -> i32 {
    x.0
}
fn printed<T: A>(x: T) {
    println!("{}", x);
}
fn passed<T>(x: T) -> i32 {
    needs(x)
}
fn needs<T: A>(x: T) -> i32 {
    x.name()
}

trait Source {
    type Item;
    fn get(&self) -> Self::Item;
}
impl Source for S {
    type Item = S;
    fn get(&self) -> S {
        S(2)
    }
}
fn item<T: Source>(x: T) -> i32 {
    x.get().name()
}
fn other<T: Source, U: Source>(x: T) -> U::Item {
    x.get()
}
fn twice<T: Copy>(x: T) -> T {
    x + x
}

fn main() {
    no_bound(S(0));
    own(S(0));
    let s: S = made();
    field(s);
    printed(S(1));
    passed(S(0));
    item(S(0));
    let _: S = other::<S, S>(S(0));
    twice(1);
}
