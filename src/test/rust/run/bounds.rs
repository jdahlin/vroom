// a method of a generic type is its bound's, whatever else its instance has
use std::fmt;
use std::fmt::Display;

trait One {
    fn name(&self) -> i32;
}
trait Two {
    fn name(&self) -> i32;
}
trait Base {
    fn name(&self) -> i32;
}
trait Derived: Base {
    fn twice(&self) -> i32 {
        self.name() * 2
    }
}
impl One for i32 {
    fn name(&self) -> i32 {
        1
    }
}
impl Two for i32 {
    fn name(&self) -> i32 {
        2
    }
}
impl Base for i32 {
    fn name(&self) -> i32 {
        3
    }
}
impl Derived for i32 {}
impl<'a> One for &'a i32 {
    fn name(&self) -> i32 {
        10
    }
}

#[derive(Clone, Copy)]
struct Own;
impl Own {
    fn name(&self) -> i32 {
        100
    }
}
impl One for Own {
    fn name(&self) -> i32 {
        101
    }
}

fn one<T: One>(x: T) -> i32 {
    x.name()
}
fn two<T: Two>(x: T) -> i32 {
    x.name()
}
fn borrowed<T: One>(x: &T) -> i32 {
    let y = x;
    y.name() + T::name(x)
}
fn cloned<T: One + Clone>(x: &T) -> i32 {
    let y = x.clone();
    let list = [y.clone(), y];
    let mut sum = 0;
    for z in list.iter() {
        sum += z.name();
    }
    let held = Some(list[0].clone());
    if let Some(z) = held {
        sum += z.name();
    }
    sum
}
fn derived<T: Derived>(x: T) -> i32 {
    x.name() + x.twice()
}
fn shown<T: fmt::Debug>(x: T, f: &mut fmt::Formatter) -> fmt::Result {
    x.fmt(f)
}

struct Holder<T> {
    value: T,
}
impl<T: Two> Holder<T> {
    fn get(&self) -> &T {
        &self.value
    }
    fn name(&self) -> i32 {
        self.value.name() + self.get().name()
    }
}
struct Text;
impl Display for Text {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        shown("a", f)?;
        "b".fmt_as(f)
    }
}
trait As {
    fn fmt_as(&self, f: &mut fmt::Formatter) -> fmt::Result;
}
impl As for str {
    fn fmt_as(&self, f: &mut fmt::Formatter) -> fmt::Result {
        Display::fmt(self, f)
    }
}

fn main() {
    println!("{} {} {}", one(5), two(5), one(&5));
    println!("{} {}", one(Own), Own.name());
    println!("{} {}", borrowed(&5), borrowed(&Own));
    println!("{} {}", cloned(&5), cloned(&Own));
    println!("{}", derived(5));
    println!("{}", Holder { value: 5 }.name());
    println!("{}", Text);
    println!("{:?} {:?} {:?}", 0..3, 1..=4, "a".."b");
}
