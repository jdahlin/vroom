/* rust-run-needs: std */
/* for<'a> in types and bounds: what is one for each 'a is taken for any of them */
use std::cell::Cell;

type Same = for<'a> fn(&'a u8, &'a u8) -> bool;
type Each = for<'a, 'b> fn(&'a u8, &'b u8) -> bool;

fn is_less(a: &u8, b: &u8) -> bool {
    a < b
}
fn one<'a>(f: fn(&'a u8, &'a u8) -> bool, a: &'a u8, b: &'a u8) -> bool {
    f(a, b)
}
fn of_static(f: fn(&'static u8) -> u8) -> u8 {
    f(&7)
}

trait Reads<'a> {
    fn read(&self, from: &'a [u8]) -> &'a [u8];
}
struct Skip(usize);
impl<'a> Reads<'a> for Skip {
    fn read(&self, from: &'a [u8]) -> &'a [u8] {
        &from[self.0..]
    }
}
fn read_all(by: &(impl for<'a> Reads<'a> + ?Sized)) -> usize {
    let own = vec![1u8, 2, 3, 4];
    by.read(&own).len()
}
fn of_one<'a>(by: &dyn Reads<'a>, from: &'a [u8]) -> usize {
    by.read(from).len()
}

fn makes<F>(f: F) -> usize
where
    for<'a> F: Fn(&'a str) -> Option<&'a str>,
{
    let own = String::from("a b c");
    f(&own).map_or(0, str::len)
}

struct Calls<F>(F);
impl<F: Fn(&mut u32)> Calls<F> {
    fn new(f: F) -> Self {
        Calls(f)
    }
}
struct Sink<'a>(Vec<Box<dyn FnMut(&u32) + 'a>>);

fn main() {
    let each: Each = is_less;
    let same: Same = each;
    println!("{} {}", same(&1, &2), one(each, &2, &1));
    let twice: fn(&u8) -> u8 = |x| x * 2;
    println!("{}", of_static(twice));
    let kept: Cell<fn(&u8) -> u8> = Cell::new(twice);
    kept.set(|x| x + 1);
    println!("{}", kept.get()(&4));

    let by: Box<dyn for<'a> Reads<'a>> = Box::new(Skip(1));
    println!("{} {} {}", read_all(&*by), read_all(&Skip(3)), of_one(&*by, &[1, 2]));
    println!("{}", makes(|s| s.split(' ').next()));
    let calls = Calls::new(|n| *n += 1);
    let mut n = 1;
    (calls.0)(&mut n);

    let mut sum = 0;
    let mut sink = Sink(Vec::new());
    sink.0.push(Box::new(|x| sum += x));
    for f in &mut sink.0 {
        f(&n);
        f(&3);
    }
    drop(sink);
    println!("{n} {sum}");
    let sorted = {
        let mut all = vec!["bb", "a", "ccc"];
        all.sort_by_key(|s| std::cmp::Reverse(s.len()));
        all
    };
    println!("{sorted:?}");
}
