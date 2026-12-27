/* rust-run-needs: core */
/* The adapters and consumers of core's own Iterator */
use std::iter;
struct Fib { a: u64, b: u64 }
impl Iterator for Fib {
    type Item = u64;
    fn next(&mut self) -> Option<u64> {
        let r = self.a; self.a = self.b; self.b += r; Some(r)
    }
}
struct Bag { items: [i32; 4] }
struct BagIter { items: [i32; 4], at: usize }
impl Iterator for BagIter {
    type Item = i32;
    fn next(&mut self) -> Option<i32> {
        if self.at == 4 { return None; }
        self.at += 1; Some(self.items[self.at - 1])
    }
}
impl IntoIterator for Bag {
    type Item = i32; type IntoIter = BagIter;
    fn into_iter(self) -> BagIter { BagIter { items: self.items, at: 0 } }
}
fn show<I: Iterator>(name: &str, it: I) where I::Item: std::fmt::Debug {
    print!("{}:", name);
    for x in it { print!(" {:?}", x); }
    println!();
}
fn adapters() {
    let a = [3, 1, 4, 1, 5, 9, 2, 6];
    show("map", a.iter().map(|x| x * 2));
    show("filter", a.iter().filter(|x| **x > 2));
    show("filter_map", a.iter().filter_map(|x| if x % 2 == 0 { Some(x / 2) } else { None }));
    show("enumerate", a.iter().enumerate().skip(6));
    show("zip", a.iter().zip(Fib { a: 0, b: 1 }).take(3));
    show("chain", (0..2).chain(7..9));
    show("rev", (0..5).rev());
    show("rev chain", (0..2).chain(7..9).rev());
    show("skip_while", a.iter().skip_while(|x| **x != 4));
    show("take_while", a.iter().take_while(|x| **x != 4));
    show("map_while", a.iter().scan(0, |sum, x| { *sum += *x; if *sum < 12 { Some(*sum) } else { None } }));
    show("step_by", (0..20).step_by(6));
    show("copied", a.iter().copied().take(2));
    show("cloned", a.iter().cloned().rev().take(2));
    show("cycle", (1..3).cycle().take(5));
    show("flat_map", (1..4).flat_map(|n| 0..n));
    show("flatten", [Some(1), None, Some(3)].iter().flatten());
    show("inspect", (0..2).inspect(|x| print!(" <{}>", x)));
    show("fuse", (0..2).fuse());
    show("inclusive", 1..=4);
    show("inclusive rev", (1..=4).rev());
    let mut p = (0..5).peekable();
    while let Some(x) = p.next() { if let Some(n) = p.peek() { print!("{}<{} ", x, n); } }
    println!();
}
fn consumers() {
    let a = [3, 1, 4, 1, 5, 9, 2, 6];
    println!("{} {}", a.iter().sum::<i32>(), (1..=5).product::<u64>());
    println!("{:?} {:?} {:?}", a.iter().max(), a.iter().min(), a.iter().max_by_key(|x| (**x % 5, **x)));
    println!("{} {:?}", a.iter().fold(0, |x, y| x * 2 + y), 24);
    println!("{} {} {}", a.iter().any(|x| *x == 9), a.iter().all(|x| *x > 1), a.iter().count());
    println!("{:?} {:?}", a.iter().position(|x| *x == 1), a.iter().rposition(|x| *x == 1));
    println!("{:?} {:?} {:?}", a.iter().find(|x| **x > 4), (0..9).nth(3), (0..9).last());
    println!("{:?}", a.iter().find_map(|x| if *x > 4 { Some(x * 100) } else { None }));
    println!("{:?} {:?}", (0..3).cmp(0..4), (0..3).eq([0, 1, 2].iter().copied()));
    println!("{} {}", (0..3).lt(0..4), (1..3).size_hint().0);
    println!("{:?}", a.iter().try_fold(0i8, |s, x| s.checked_add(*x as i8 * 10)));
    println!("{:?}", ["1", "2"].iter().map(|s| s.len()).sum::<usize>());
    let mut total = 0; a.iter().for_each(|x| total += x); println!("{}", total);
    println!("{:?}", a.iter().min_by(|x, y| y.cmp(x)));
    let r: Result<i32, &str> = [Ok(1), Err("no"), Ok(3)].iter().copied().sum(); println!("{:?}", r);
    let o: Option<i32> = [Some(1), Some(3)].iter().copied().sum(); println!("{:?}", o);
    println!("{}", (0..5).len());
    let all: Option<()> = (0..3).map(|x| if x < 9 { Some(()) } else { None }).collect(); println!("{:?}", all);
}
fn sources() {
    show("fib", Fib { a: 0, b: 1 }.take_while(|x| *x < 40));
    for x in (Bag { items: [1, 2, 3, 4] }) { print!("{} ", x); }
    println!();
    show("once", iter::once(5).chain(iter::empty()));
    show("repeat", iter::repeat('x').take(3));
    let mut n = 0;
    show("from_fn", iter::from_fn(|| { n += 1; if n < 4 { Some(n * n) } else { None } }));
    show("successors", iter::successors(Some(1u32), |x| x.checked_mul(10)).take(4));
    show("repeat_with", iter::repeat_with(|| 7).take(2));
    let mut it = 0..10;
    show("by_ref", it.by_ref().take(3));
    show("rest", it);
    show("chars", ('a'..='e').rev());
}
#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
enum Level { Low, High(i32), Named { a: u8, b: char } }
#[derive(Debug, PartialEq, PartialOrd)]
struct Point { x: f64, y: f64 }
#[derive(PartialEq, Eq, PartialOrd, Ord, Debug)]
struct Pair<T>(T, [T; 2]);
fn ordering() {
    let l = [Level::Named { a: 1, b: 'x' }, Level::High(2), Level::Low, Level::High(-2)];
    println!("{:?} {:?}", l.iter().min(), l.iter().max());
    println!("{:?} {}", l[1].cmp(&l[3]), l[0] > l[1]);
    let (p, q) = (Point { x: 1.0, y: f64::NAN }, Point { x: 1.0, y: 2.0 });
    println!("{:?} {} {:?}", p.partial_cmp(&q), p < q, q.partial_cmp(&Point { x: 1.0, y: 1.5 }));
    println!("{:?}", Pair(1, [2, 3]).cmp(&Pair(1, [2, 4])));
    println!("{:?} {}", Some(3).cmp(&None), Ok::<i32, i32>(5) < Err(1));
    println!("{:?} {}", (1, 'a').cmp(&(1, 'b')), (1, 2.5) < (1, 2.0));
}
fn main() { adapters(); consumers(); sources(); ordering(); }
