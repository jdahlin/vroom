/* rust-run-needs: core */
// operators and conversions of a program's own types, iterators
use std::borrow::Cow;
use std::convert::TryFrom;
use std::iter::{self, FromIterator};
use std::ops::{Add, AddAssign, Deref, DerefMut, Index, IndexMut, Mul, Neg, RangeInclusive};
use std::str::FromStr;
#[derive(Debug, Clone, Copy, PartialEq, Default)]
struct V2<T> {
    x: T,
    y: T,
}
impl<T: Add<Output = T>> Add for V2<T> {
    type Output = Self;
    fn add(self, o: Self) -> Self {
        V2 {
            x: self.x + o.x,
            y: self.y + o.y,
        }
    }
}
impl<T: Mul<Output = T> + Copy> Mul<T> for V2<T> {
    type Output = V2<T>;
    fn mul(self, k: T) -> V2<T> {
        V2 {
            x: self.x * k,
            y: self.y * k,
        }
    }
}
impl<T: Neg<Output = T>> Neg for V2<T> {
    type Output = V2<T>;
    fn neg(self) -> Self {
        V2 {
            x: -self.x,
            y: -self.y,
        }
    }
}
impl<T: AddAssign> AddAssign for V2<T> {
    fn add_assign(&mut self, o: Self) {
        self.x += o.x;
        self.y += o.y;
    }
}
impl<T: Add<Output = T> + Default> iter::Sum for V2<T> {
    fn sum<I: Iterator<Item = Self>>(i: I) -> Self {
        i.fold(V2::default(), |a, b| a + b)
    }
}
struct Matrix<const R: usize, const C: usize>([[f64; C]; R]);
impl<const R: usize, const C: usize> Index<(usize, usize)> for Matrix<R, C> {
    type Output = f64;
    fn index(&self, (r, c): (usize, usize)) -> &f64 {
        &self.0[r][c]
    }
}
impl<const R: usize, const C: usize> IndexMut<(usize, usize)> for Matrix<R, C> {
    fn index_mut(&mut self, (r, c): (usize, usize)) -> &mut f64 {
        &mut self.0[r][c]
    }
}
impl<const R: usize, const K: usize, const C: usize> Mul<&Matrix<K, C>> for &Matrix<R, K> {
    type Output = Matrix<R, C>;
    fn mul(self, o: &Matrix<K, C>) -> Matrix<R, C> {
        let mut m = Matrix([[0.0; C]; R]);
        for r in 0..R {
            for c in 0..C {
                m[(r, c)] = (0..K).map(|k| self[(r, k)] * o[(k, c)]).sum();
            }
        }
        m
    }
}
#[derive(Debug, PartialEq, Eq, Clone, Copy)]
struct Rgb(u8, u8, u8);
impl FromStr for Rgb {
    type Err = String;
    fn from_str(s: &str) -> Result<Self, Self::Err> {
        let h = s
            .strip_prefix('#')
            .ok_or_else(|| format!("no # in {:?}", s))?;
        if h.len() != 6 {
            return Err(format!("{} digits", h.len()));
        }
        let p =
            |r: std::ops::Range<usize>| u8::from_str_radix(&h[r], 16).map_err(|e| e.to_string());
        Ok(Rgb(p(0..2)?, p(2..4)?, p(4..6)?))
    }
}
impl TryFrom<&[u8]> for Rgb {
    type Error = usize;
    fn try_from(b: &[u8]) -> Result<Self, usize> {
        match b {
            [r, g, b] => Ok(Rgb(*r, *g, *b)),
            [r, .., b] if r == b => Ok(Rgb(*r, 0, *b)),
            o => Err(o.len()),
        }
    }
}
impl From<Rgb> for u32 {
    fn from(c: Rgb) -> u32 {
        u32::from(c.0) << 16 | u32::from(c.1) << 8 | c.2 as u32
    }
}
fn clean(s: &str) -> Cow<'_, str> {
    if s.contains(' ') {
        Cow::Owned(s.replace(' ', "_"))
    } else {
        s.into()
    }
}
struct Guard<'a> {
    v: &'a mut Vec<i32>,
    at: usize,
}
impl Deref for Guard<'_> {
    type Target = [i32];
    fn deref(&self) -> &[i32] {
        &self.v[self.at..]
    }
}
impl DerefMut for Guard<'_> {
    fn deref_mut(&mut self) -> &mut [i32] {
        let at = self.at;
        &mut self.v[at..]
    }
}
struct Fib {
    a: u64,
    b: u64,
}
impl Iterator for Fib {
    type Item = u64;
    fn next(&mut self) -> Option<u64> {
        let r = self.a;
        self.a = self.b;
        self.b += r;
        Some(r)
    }
}
struct Bag(Vec<i32>);
impl FromIterator<i32> for Bag {
    fn from_iter<I: IntoIterator<Item = i32>>(i: I) -> Self {
        let mut v: Vec<i32> = i.into_iter().collect();
        v.sort_unstable();
        Bag(v)
    }
}
impl IntoIterator for Bag {
    type Item = i32;
    type IntoIter = std::vec::IntoIter<i32>;
    fn into_iter(self) -> Self::IntoIter {
        self.0.into_iter()
    }
}
impl<'a> IntoIterator for &'a Bag {
    type Item = &'a i32;
    type IntoIter = std::slice::Iter<'a, i32>;
    fn into_iter(self) -> Self::IntoIter {
        self.0.iter()
    }
}
trait Shape {
    fn area(&self) -> f64;
    fn name(&self) -> String {
        String::from("shape")
    }
}
struct Sq(f64);
struct Ci {
    r: f64,
}
impl Shape for Sq {
    fn area(&self) -> f64 {
        self.0 * self.0
    }
    fn name(&self) -> String {
        "square".into()
    }
}
impl Shape for Ci {
    fn area(&self) -> f64 {
        std::f64::consts::PI * self.r.powi(2)
    }
}
fn compose<A, B, C>(f: impl Fn(A) -> B, g: impl Fn(B) -> C) -> impl Fn(A) -> C {
    move |x| g(f(x))
}
fn boxed(n: i32) -> Box<dyn Fn(i32) -> i32> {
    if n > 0 {
        Box::new(move |x| x + n)
    } else {
        Box::new(|x| -x)
    }
}
fn within(r: &RangeInclusive<i32>, x: i32) -> bool {
    r.contains(&x)
}
fn main() {
    let v = vec![V2 { x: 1, y: 2 }, V2 { x: 3, y: 4 }];
    let mut s: V2<i32> = v.iter().copied().sum();
    s += -v[0] * 2;
    println!("{:?}", s);
    let a = Matrix([[1.0, 2.0, 3.0], [4.0, 5.0, 6.0]]);
    let b = Matrix([[1.0, 0.0], [0.0, 1.0], [2.0, 2.0]]);
    println!("{:?}", (&a * &b).0);
    for t in ["#ff8000", "ff", "#12", "#zz0000"] {
        println!("{:?}", t.parse::<Rgb>());
    }
    println!(
        "{:?} {:?} {:?} {:#x}",
        Rgb::try_from(&[1u8, 2, 3][..]),
        Rgb::try_from(&[1u8, 2, 3, 1][..]),
        Rgb::try_from(&[][..]),
        u32::from(Rgb(1, 2, 3))
    );
    for t in ["a b", "ab"] {
        match clean(t) {
            Cow::Borrowed(b) => println!("borrowed {}", b),
            Cow::Owned(o) => println!("owned {}", o),
        }
    }
    let mut data = vec![5, 3, 9, 1];
    {
        let mut g = Guard {
            v: &mut data,
            at: 1,
        };
        g.sort();
        g[0] = 7;
        println!("{} {:?}", g.len(), g.iter().max());
    }
    println!("{:?}", data);
    println!(
        "{:?}",
        Fib { a: 0, b: 1 }
            .skip(5)
            .step_by(3)
            .take_while(|&x| x < 5000)
            .collect::<Vec<_>>()
    );
    let bag: Bag = [3, 1, 2].iter().cloned().collect();
    for x in &bag {
        print!("{} ", x);
    }
    println!(
        "{}",
        bag.into_iter()
            .rev()
            .map(|x| x.to_string())
            .collect::<Vec<_>>()
            .concat()
    );
    let shapes: Vec<Box<dyn Shape>> = vec![Box::new(Sq(2.0)), Box::new(Ci { r: 1.0 })];
    println!(
        "{:.3} {:?}",
        shapes.iter().map(|s| s.area()).sum::<f64>(),
        shapes.iter().map(|s| s.name()).collect::<Vec<_>>()
    );
    println!(
        "{} {} {}",
        compose(|x: i32| x + 1, |y| format!("<{}>", y))(4),
        boxed(3)(4),
        boxed(0)(4)
    );
    let words = ["apple", "bob", "cat"];
    let (short, long): (Vec<&str>, Vec<&str>) = words.iter().partition(|w| w.len() < 4);
    println!("{:?} {:?}", short, long);
    println!(
        "{:?} {:?}",
        words
            .iter()
            .zip(1..)
            .map(|(w, i)| w.len() * i)
            .collect::<Vec<_>>(),
        words.iter().position(|w| w.starts_with('c'))
    );
    println!(
        "{:?}",
        (1..=4)
            .flat_map(|i| (0..i).map(move |j| i * j))
            .filter(|x| x % 2 == 0)
            .fold(String::new(), |mut s, x| {
                s.push_str(&x.to_string());
                s
            })
    );
    println!(
        "{:?} {:?}",
        ["1", "2", "x"]
            .iter()
            .map(|s| s.parse::<i32>())
            .collect::<Result<Vec<_>, _>>()
            .is_err(),
        ["1", "2"]
            .iter()
            .map(|s| s.parse::<i32>().ok())
            .collect::<Option<Vec<_>>>()
    );
    println!(
        "{} {} {:?}",
        within(&(1..=5), 5),
        i32::MAX.wrapping_add(1),
        200u8.checked_add(100)
    );
    println!(
        "{:?} {:?}",
        data.chunks(3)
            .map(|c| c.iter().sum::<i32>())
            .collect::<Vec<_>>(),
        data.windows(2).map(|w| w[1] - w[0]).collect::<Vec<_>>()
    );
    let mut arr = [[0u8; 3]; 2];
    arr[1][2] = 9;
    println!("{:?} {}", arr, std::mem::size_of_val(&arr));
    let mut o = Some(3);
    if let Some(x) = o.as_mut() {
        *x += 1;
    }
    println!("{:?}", o.take());
    println!("{:?}", o.get_or_insert(8));
    let text = String::from("héllo wörld");
    println!(
        "{} {} {:?} {:?}",
        text.len(),
        text.chars().count(),
        text.find('w'),
        text.char_indices().nth(2)
    );
    println!(
        "{}",
        text.bytes()
            .map(|b| format!("{:02x}", b))
            .collect::<String>()
    );
}
