use std::fmt::Debug;
use std::ops::Add;
#[derive(Debug, Clone, Copy, PartialEq)]
struct Matrix<const R: usize, const C: usize> { cells: [[i32; C]; R] }
impl<const R: usize, const C: usize> Matrix<R, C> {
    const CELLS: usize = R * C;
    fn zero() -> Self { Matrix { cells: [[0; C]; R] } }
    fn transposed(&self) -> Matrix<C, R> {
        let mut made = Matrix::<C, R>::zero();
        for r in 0..R { for c in 0..C { made.cells[c][r] = self.cells[r][c]; } }
        made
    }
    fn times<const K: usize>(&self, other: &Matrix<C, K>) -> Matrix<R, K> {
        let mut made = Matrix::zero();
        for r in 0..R { for k in 0..K { for c in 0..C {
            made.cells[r][k] += self.cells[r][c] * other.cells[c][k];
        } } }
        made
    }
}
impl<const R: usize, const C: usize> Add for Matrix<R, C> {
    type Output = Self;
    fn add(mut self, b: Self) -> Self {
        for r in 0..R { for c in 0..C { self.cells[r][c] += b.cells[r][c]; } }
        self
    }
}
struct Stack<T, const N: usize = 4> { items: [Option<T>; N], count: usize }
impl<T: Copy + Debug, const N: usize> Stack<T, N> {
    fn new() -> Self { Stack { items: [None; N], count: 0 } }
    fn push(&mut self, x: T) -> bool {
        if self.count == N { return false; }
        self.items[self.count] = Some(x);
        self.count += 1;
        true
    }
    fn capacity(&self) -> usize { N }
}
trait Shape { const SIDES: u32; fn name(&self) -> &'static str; }
struct Polygon<const N: u32>;
impl<const N: u32> Shape for Polygon<N> {
    const SIDES: u32 = N;
    fn name(&self) -> &'static str { match N { 3 => "triangle", 4 => "square", _ => "polygon" } }
}
trait Total { fn total(&self) -> i64; }
impl<const N: usize> Total for [i64; N] {
    fn total(&self) -> i64 { let mut t = 0; for x in self { t += x; } t + N as i64 }
}
fn first<T: Copy, const N: usize>(a: [T; N]) -> (T, usize) { (a[0], N) }
fn signed<const X: i8>() -> i32 { X as i32 * 2 }
fn flag<const B: bool>(x: i32) -> i32 { if B { x } else { -x } }
fn letter<const C: char>() -> char { C }
fn fill<const N: usize>(x: u8) -> [u8; N] { [x; N] }
const SIZE: usize = 3;
fn show<S: Shape>(s: S) { println!("{} {}", s.name(), S::SIDES); }
fn deeper<const N: usize>() -> usize { inner::<N, { SIZE + 2 }>() + inner::<{ N }, SIZE>() }
fn inner<const A: usize, const B: usize>() -> usize { A * 10 + B }
fn apply<const N: usize>(f: impl Fn(usize) -> i32) -> [i32; N] {
    let mut made = [0; N];
    for i in 0..N { made[i] = f(i); }
    made
}
fn main() {
    let a = Matrix::<2, 3> { cells: [[1, 2, 3], [4, 5, 6]] };
    println!("{:?}", a.transposed());
    println!("{:?} {}", a.times(&a.transposed()), Matrix::<2, 3>::CELLS);
    println!("{:?} {}", a + a, a == a.transposed().transposed());
    let mut s: Stack<u8> = Stack::new();
    for i in 0..6 { print!("{} ", s.push(i)); }
    println!("{:?} {}", s.items, s.capacity());
    let mut t = Stack::<i32, 2>::new();
    t.push(5);
    println!("{:?} {}", t.items, t.capacity());
    show(Polygon::<3>); show(Polygon::<4>); show(Polygon::<9>);
    println!("{} {}", [1i64, 2, 3].total(), [5i64; 10].total());
    println!("{:?} {:?}", first([1.5, 2.5]), first(['a'; 7]));
    println!("{} {} {}", signed::<-5>(), signed::<{ 3 + 4 }>(), signed::<-128>());
    println!("{} {} {}", flag::<true>(3), flag::<false>(3), letter::<'é'>());
    let b: [u8; 5] = fill(7);
    println!("{:?} {:?}", b, fill::<SIZE>(1));
    println!("{}", deeper::<7>());
    let k = 10;
    println!("{:?}", apply::<4>(|i| i as i32 * k));
    println!("{}", std::mem::size_of::<Stack<u16, 8>>());
}
