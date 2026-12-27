/* rust-run-needs: std */
// visitors, trees and lists of a program's own, the maps and sets
use std::collections::{hash_map::Entry, BTreeMap, BTreeSet, HashMap, LinkedList};
use std::fmt::{self, Debug, Display, Write};
use std::marker::PhantomData;
mod bank {
    use std::collections::HashMap;
    #[derive(Debug, PartialEq)]
    pub enum Error {
        Missing(u32),
        Short { need: u64, have: u64 },
    }
    impl std::fmt::Display for Error {
        fn fmt(&self, f: &mut std::fmt::Formatter) -> std::fmt::Result {
            match *self {
                Error::Missing(id) => write!(f, "no account {}", id),
                Error::Short { need, have } => write!(f, "need {need} have {have}"),
            }
        }
    }
    impl std::error::Error for Error {}
    #[derive(Default)]
    pub struct Bank {
        accounts: HashMap<u32, u64>,
        pub(crate) log: Vec<String>,
    }
    impl Bank {
        pub fn put(&mut self, id: u32, n: u64) -> &mut Self {
            *self.accounts.entry(id).or_default() += n;
            self
        }
        pub fn take(&mut self, id: u32, n: u64) -> Result<u64, Error> {
            let a = self.accounts.get_mut(&id).ok_or(Error::Missing(id))?;
            if *a < n {
                return Err(Error::Short { need: n, have: *a });
            }
            *a -= n;
            self.log.push(format!("{id}-{n}"));
            Ok(*a)
        }
        pub fn total(&self) -> u64 {
            self.accounts.values().sum()
        }
    }
}
use bank::{Bank, Error as BankError};
struct Meters;
struct Feet;
struct Length<U> {
    v: f64,
    unit: PhantomData<U>,
}
impl<U> Clone for Length<U> {
    fn clone(&self) -> Self {
        *self
    }
}
impl<U> Copy for Length<U> {}
impl From<Length<Feet>> for Length<Meters> {
    fn from(f: Length<Feet>) -> Self {
        Length {
            v: f.v * 0.3048,
            unit: PhantomData,
        }
    }
}
trait Visitor {
    type Out;
    fn num(&mut self, n: i64) -> Self::Out;
    fn bin(&mut self, op: char, a: &Expr, b: &Expr) -> Self::Out;
}
enum Expr {
    Num(i64),
    Bin(Box<Expr>, char, Box<Expr>),
}
impl Expr {
    fn accept<V: Visitor>(&self, v: &mut V) -> V::Out {
        match self {
            Expr::Num(n) => v.num(*n),
            Expr::Bin(a, op, b) => v.bin(*op, a, b),
        }
    }
}
struct Eval;
struct Show {
    depth: usize,
}
impl Visitor for Eval {
    type Out = Option<i64>;
    fn num(&mut self, n: i64) -> Option<i64> {
        Some(n)
    }
    fn bin(&mut self, op: char, a: &Expr, b: &Expr) -> Option<i64> {
        let (a, b) = (a.accept(self)?, b.accept(self)?);
        match op {
            '+' => a.checked_add(b),
            '*' => a.checked_mul(b),
            '/' => a.checked_div(b),
            _ => None,
        }
    }
}
impl Visitor for Show {
    type Out = String;
    fn num(&mut self, n: i64) -> String {
        n.to_string()
    }
    fn bin(&mut self, op: char, a: &Expr, b: &Expr) -> String {
        self.depth += 1;
        let s = format!("({} {} {})", a.accept(self), op, b.accept(self));
        s
    }
}
fn bin(a: Expr, op: char, b: Expr) -> Expr {
    Expr::Bin(Box::new(a), op, Box::new(b))
}
#[derive(Debug)]
enum Tree<K, V> {
    Leaf,
    Node(Box<(Tree<K, V>, K, V, Tree<K, V>)>),
}
impl<K: Ord, V> Tree<K, V> {
    fn insert(self, k: K, v: V) -> Self {
        match self {
            Tree::Leaf => Tree::Node(Box::new((Tree::Leaf, k, v, Tree::Leaf))),
            Tree::Node(n) => {
                let (l, nk, nv, r) = *n;
                if k < nk {
                    Tree::Node(Box::new((l.insert(k, v), nk, nv, r)))
                } else {
                    Tree::Node(Box::new((l, nk, nv, r.insert(k, v))))
                }
            }
        }
    }
    fn walk<'a>(&'a self, f: &mut dyn FnMut(&'a K, &'a V)) {
        if let Tree::Node(n) = self {
            n.0.walk(f);
            f(&n.1, &n.2);
            n.3.walk(f);
        }
    }
}
struct List<T> {
    head: Option<Box<Cell<T>>>,
    len: usize,
}
struct Cell<T> {
    v: T,
    next: Option<Box<Cell<T>>>,
}
impl<T> List<T> {
    fn new() -> Self {
        List { head: None, len: 0 }
    }
    fn push(&mut self, v: T) {
        let next = self.head.take();
        self.head = Some(Box::new(Cell { v, next }));
        self.len += 1;
    }
    fn pop(&mut self) -> Option<T> {
        self.head.take().map(|c| {
            self.head = c.next;
            self.len -= 1;
            c.v
        })
    }
    fn reverse(&mut self) {
        let mut prev = None;
        let mut at = self.head.take();
        while let Some(mut c) = at {
            at = c.next.take();
            c.next = prev;
            prev = Some(c);
        }
        self.head = prev;
    }
    fn iter(&self) -> Iter<'_, T> {
        Iter {
            next: self.head.as_deref(),
        }
    }
}
struct Iter<'a, T> {
    next: Option<&'a Cell<T>>,
}
impl<'a, T> Iterator for Iter<'a, T> {
    type Item = &'a T;
    fn next(&mut self) -> Option<&'a T> {
        self.next.map(|c| {
            self.next = c.next.as_deref();
            &c.v
        })
    }
}
fn show_all<T>(items: &[T]) -> String
where
    T: Display + Debug,
{
    let mut s = String::new();
    for (i, x) in items.iter().enumerate() {
        if i > 0 {
            s += ", ";
        }
        write!(s, "{}/{:?}", x, x).unwrap();
    }
    s
}
struct Hex<'a>(&'a [u8]);
impl fmt::LowerHex for Hex<'_> {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        for b in self.0 {
            write!(f, "{:02x}", b)?;
        }
        Ok(())
    }
}
struct Pad(i32);
impl Display for Pad {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        f.pad(&format!("p{}", self.0))
    }
}
impl Debug for Pad {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("Pad")
            .field("v", &self.0)
            .field("w", &[1, 2])
            .finish()
    }
}
const PRIMES: [u32; 5] = [2, 3, 5, 7, 11];
static NAMES: &[(&str, u32)] = &[("a", 1), ("b", 2)];
const fn gcd(a: u32, b: u32) -> u32 {
    if b == 0 {
        a
    } else {
        gcd(b, a % b)
    }
}
const G: u32 = gcd(48, 36);
fn main() {
    let mut b = Bank::default();
    b.put(1, 100).put(2, 50).put(1, 5);
    println!(
        "{:?} {} {}",
        b.take(1, 30),
        b.take(2, 60).unwrap_err(),
        b.take(9, 1).unwrap_err()
    );
    println!(
        "{} {:?} {}",
        b.total(),
        b.log.clone(),
        b.take(7, 1) == Err(BankError::Missing(7))
    );
    let f = Length::<Feet> {
        v: 10.0,
        unit: PhantomData,
    };
    let m: Length<Meters> = f.into();
    println!("{:.3} {}", m.v, f.v);
    let e = bin(
        bin(Expr::Num(2), '+', Expr::Num(3)),
        '*',
        bin(Expr::Num(8), '/', Expr::Num(2)),
    );
    let mut s = Show { depth: 0 };
    println!(
        "{} = {:?} {}",
        e.accept(&mut s),
        e.accept(&mut Eval),
        s.depth
    );
    println!(
        "{:?}",
        bin(Expr::Num(1), '/', Expr::Num(0)).accept(&mut Eval)
    );
    let mut t = Tree::Leaf;
    for (i, w) in "one two three four".split(' ').enumerate() {
        t = t.insert(w.to_string(), i);
    }
    let mut out = vec![];
    t.walk(&mut |k, v| out.push((k.as_str(), *v)));
    println!("{:?}", out);
    let mut l = List::new();
    for i in 0..4 {
        l.push(i.to_string());
    }
    l.reverse();
    println!(
        "{:?} {:?} {}",
        l.iter().cloned().collect::<Vec<String>>(),
        l.pop(),
        l.len
    );
    println!(
        "{} {:x} [{:>5}] [{:-<5}] {:#?}",
        show_all(&["a", "b"]),
        Hex(&[1, 171]),
        Pad(1),
        Pad(2),
        Pad(3)
    );
    println!(
        "{} {} {:?} {}",
        PRIMES.iter().product::<u32>(),
        G,
        NAMES.iter().find(|n| n.0 == "b"),
        NAMES.len()
    );
    let mut h: HashMap<String, Vec<u32>> = HashMap::with_capacity(4);
    match h.entry("k".into()) {
        Entry::Occupied(_) => unreachable!(),
        Entry::Vacant(v) => {
            v.insert(vec![1]).push(2);
        }
    }
    if let Entry::Occupied(mut o) = h.entry("k".into()) {
        o.get_mut().push(3);
        println!("{:?}", o.remove());
    }
    println!("{}", h.is_empty());
    let mut bt: BTreeMap<i32, char> = (0..20).zip('a'..).collect();
    let mut bt: BTreeMap<i32, char> = bt.into_iter().filter(|(k, _)| k % 3 == 0).collect();
    println!(
        "{:?} {:?} {:?}",
        bt.range(4..13).collect::<Vec<_>>(),
        bt.keys().next(),
        bt.len()
    );
    println!("{:?}", bt.split_off(&10));
    let x: BTreeSet<i32> = (1..6).collect();
    let y: BTreeSet<i32> = (4..9).collect();
    println!(
        "{:?} {:?} {:?}",
        x.intersection(&y).collect::<Vec<_>>(),
        &x - &y,
        x.symmetric_difference(&y).count()
    );
    let mut ll: LinkedList<i32> = (0..3).collect();
    ll.push_front(-1);
    ll.append(&mut LinkedList::from(
        [7, 8].iter().copied().collect::<LinkedList<_>>(),
    ));
    println!("{:?} {:?}", ll, ll.back());
    let mut v: Vec<i32> = (1..=10).collect();
    let d: Vec<i32> = v.drain(2..5).collect();
    v.retain(|x| x % 2 == 0);
    v.dedup();
    v.insert(1, 99);
    v.swap(0, 2);
    v.extend_from_slice(&[1, 1]);
    v.dedup();
    v.truncate(6);
    println!(
        "{:?} {:?} {:?} {:?}",
        d,
        v,
        v.binary_search(&99).is_ok(),
        v.iter().min_by_key(|x| (**x - 7).abs())
    );
    v.rotate_left(2);
    println!(
        "{:?} {:?} {:?}",
        v,
        v.split_first(),
        v.iter().rposition(|&x| x == 1)
    );
    println!(
        "{:?} {:?} {:?}",
        "a,b,,c".split(',').collect::<Vec<_>>(),
        "k=v=w".splitn(2, '=').collect::<Vec<_>>(),
        " x y ".trim().rsplit(' ').collect::<Vec<_>>()
    );
    println!(
        "{:?} {} {}",
        "Mary had"
            .char_indices()
            .filter(|(_, c)| c.is_uppercase())
            .collect::<Vec<_>>(),
        "abc" < "abd",
        "x".repeat(3)
    );
    println!(
        "{:?} {:?}",
        "line1\nline2".lines().last(),
        "abcabc".matches("bc").count()
    );
    println!(
        "{:?} {:?} {:?} {:?}",
        i32::from_str_radix("-ff", 16),
        "300".parse::<u8>().map_err(|e| e.to_string()),
        "1e3".parse::<f64>(),
        "tru".parse::<bool>().is_err()
    );
    println!(
        "{} {} {} {}",
        u8::MAX.saturating_add(1),
        (-7i32).rem_euclid(3),
        (-7i32) / 2,
        7u32.pow(3)
    );
    println!(
        "{} {} {:?} {}",
        0.1 + 0.2,
        1e21,
        f64::NAN.max(1.0),
        (2.5f64).round()
    );
    println!(
        "{:?} {}",
        (
            300i32 as u8,
            -1i32 as u32,
            3.99f32 as i32,
            f32::INFINITY as i32,
            'a' as u32,
            97u8 as char
        ),
        u128::MAX
    );
}
