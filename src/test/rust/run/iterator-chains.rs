/* rust-run-needs: std */
/* each level of a type asks twice for the one below: B: Iterator<Item =
   A::Item> */
fn next(n: u32) -> Box<dyn Iterator<Item = u32>> { Box::new(0..n) }

fn main() {
    let k = 1;
    let i = std::iter::empty();
    let i = i.chain(next(1).map(move |v| v + k));
    let i = i.chain(next(2).map(move |v| v + k));
    let i = i.chain(next(3).map(move |v| v + k));
    let i = i.chain(next(4).map(move |v| v + k));
    let i = i.chain(next(5).map(move |v| v + k));
    let i = i.chain(next(6).map(move |v| v + k));
    let i = i.chain(next(7).map(move |v| v + k));
    let i = i.chain(next(8).map(move |v| v + k));
    let i = i.chain(next(9).map(move |v| v + k));
    let i = i.chain(next(10).map(move |v| v + k));
    println!("{}", i.sum::<u32>());
}
