use std::ops::{Index, IndexMut};
struct Grid { cells: [i32; 6], w: usize }
impl Index<(usize, usize)> for Grid { type Output = i32; fn index(&self, at: (usize, usize)) -> &i32 { &self.cells[at.1 * self.w + at.0] } }
impl IndexMut<(usize, usize)> for Grid { fn index_mut(&mut self, at: (usize, usize)) -> &mut i32 { &mut self.cells[at.1 * self.w + at.0] } }
impl Index<&str> for Grid { type Output = [i32]; fn index(&self, at: &str) -> &[i32] { if at == "first" { &self.cells[..self.w] } else { &self.cells[self.w..] } } }
fn kind(x: &[i32]) -> i32 {
    match x {
        [] => 0,
        [a] => *a,
        [1, .., 9] => 19,
        [first, middle @ .., last] => first * 100 + middle.len() as i32 * 10 + last,
    }
}
fn sum(x: &[i32]) -> i32 { if let [first, rest @ ..] = x { first + sum(rest) } else { 0 } }
fn text(x: &[&str]) -> usize { match x { ["add", a] => a.len(), ["neg"] => 100, [_, _, ..] => 2, _ => 0 } }
fn halves(x: &mut [u8]) { if let [a, .., b] = x { std::mem::swap(a, b); } if let [ref mut a, ..] = *x { *a += 1; } }
fn sign(n: i32) -> &'static str {
    let s;
    if n < 0 { s = "neg"; } else if n == 0 { s = "zero"; } else { s = "pos"; }
    s
}
fn main() {
    println!("{} {} {} {} {}", kind(&[]), kind(&[7]), kind(&[1, 5, 5, 9]), kind(&[2, 3, 4, 5]), kind(&[2, 4]));
    println!("{}", sum(&[1, 2, 3, 4]));
    println!("{} {} {} {}", text(&["add", "xyz"]), text(&["neg"]), text(&["a", "b", "c"]), text(&[]));
    let mut b = [1u8, 2, 3];
    halves(&mut b);
    println!("{:?}", b);
    let [x, y, z] = b;
    println!("{} {} {}", x, y, z);
    let [h, t @ ..] = [1, 2, 3, 4];
    println!("{} {:?}", h, t);
    let [_, ref m @ .., _] = [1, 2, 3, 4];
    println!("{:?}", m);
    let mut g = Grid { cells: [0; 6], w: 3 };
    g[(1, 1)] = 5;
    g[(0, 0)] += 2;
    g[(0, 0)] += 2;
    let k = &mut g[(2, 1)];
    *k = 8;
    println!("{:?} {}", g.cells, g[(1, 1)]);
    println!("{:?} {:?} {}", &g["first"], &g["rest"], g["rest"].len());
    println!("{} {} {}", sign(-4), sign(0), sign(9));
    let (p, q): (i32, u8);
    p = 5; q = 6;
    println!("{} {}", p, q);
    for i in 0..3 { let d; d = i * 2; print!("{} ", d); }
    println!("{}", match [true, false] { [true, _] => 1, [false, true] => 2, [false, false] => 3 });
    let v = [[1, 2], [3, 4]];
    match v { [[a, _], [_, d]] => println!("{} {}", a, d) }
}
