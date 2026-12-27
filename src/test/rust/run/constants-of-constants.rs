#[derive(Debug, Clone, Copy, PartialEq)]
enum K { None, One(&'static str), Many(&'static [K]), Num(f64), Wide(u128) }
const fn many(n: usize) -> K { if n == 0 { K::None } else { K::Num(n as f64 / 2.0) } }
fn double(x: i32) -> i32 { x * 2 }
const TREE: K = K::Many(&[K::One("a"), K::Many(&[many(0), many(3)]), K::Wide(u128::MAX - 1), K::Num(1.0 / 0.0)]);
const FNS: [(&str, fn(i32) -> i32); 3] = [("d", double), ("c", |x| x + 1), ("n", { const fn n(x: i32) -> i32 { -x } n })];
const NONE: [Option<&'static [u8]>; 2] = [None; 2];
const TAIL: &[u8] = b"hello";
const WORDS: &[&str] = &["x", if matches!(many(1), K::Num(_)) { "y" } else { "z" }];
union U { a: u32, b: f32 }
const BITS: u32 = unsafe { U { b: 1.5 }.a };
const UN: U = U { b: 2.5 };
trait Tr { const NAME: &'static str; const LIST: &'static [u32]; const BOTH: (&'static str, usize) = (Self::NAME, Self::LIST.len()); }
struct P<T>(T);
impl<T: Tr> Tr for P<T> { const NAME: &'static str = T::NAME; const LIST: &'static [u32] = &[T::LIST[0] + 1, T::LIST.len() as u32]; }
impl Tr for u8 { const NAME: &'static str = "u8"; const LIST: &'static [u32] = &[1, 2, 3]; }
impl Tr for i8 { const NAME: &'static str = "i8"; const LIST: &'static [u32] = &[7]; const BOTH: (&'static str, usize) = ("own", 9); }
struct Arr<const N: usize>;
impl<const N: usize> Arr<N> { const ID: [usize; N] = { let mut a = [0; N]; let mut i = 0; while i < N { a[i] = i * i; i += 1; } a }; }
fn show<T: Tr>() -> &'static [u32] { println!("{} {:?} {:?}", T::NAME, T::LIST, T::BOTH); T::LIST }
fn pick(i: usize) -> &'static K { match TREE { K::Many(l) => &l[i], _ => &TREE } }
const PTR: *const u32 = &5;
static mut COUNT: u32 = 3;
static NAMES: [&str; 2] = ["p", K1.0];
const K1: (&str, i64) = ("q", -(1 << 40));
fn main() {
    println!("{:?} {:?}", pick(1), pick(3));
    if let K::Many([K::One(s), _, K::Wide(w), _]) = TREE { println!("{} {}", s, w); }
    for (n, f) in FNS.iter() { println!("{} {}", n, f(20)); }
    println!("{:?} {:?} {:?} {}", NONE, TAIL, WORDS, BITS);
    println!("{}", unsafe { UN.b });
    let a = show::<P<P<u8>>>(); let b = show::<P<i8>>(); let c = show::<i8>(); println!("{:?}", (a, b, c));
    println!("{:?} {:?}", Arr::<5>::ID, Arr::<0>::ID);
    println!("{}", unsafe { *PTR });
    unsafe { COUNT += 1; let c = COUNT; println!("{}", c); }
    println!("{:?} {:?}", NAMES, K1);
    println!("{:?}", TREE == TREE);
}
