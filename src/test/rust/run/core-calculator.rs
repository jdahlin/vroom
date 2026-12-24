/* rust-run-needs: core */
use std::fmt::Debug;
// a small calculator: core's str, slice, num and char at work together
#[derive(Debug, Clone, Copy, PartialEq)]
enum Token { Number(f64), Plus, Minus, Times, Over, Open, Close }
struct Lexer<'a> { rest: &'a str }
impl<'a> Iterator for Lexer<'a> {
    type Item = Result<Token, char>;
    fn next(&mut self) -> Option<Self::Item> {
        self.rest = self.rest.trim_start();
        let c = self.rest.chars().next()?;
        if c.is_ascii_digit() {
            let end = self.rest.find(|c: char| !c.is_ascii_digit() && c != '.').unwrap_or(self.rest.len());
            let (n, rest) = self.rest.split_at(end);
            self.rest = rest;
            return Some(n.parse().map(Token::Number).map_err(|_| c));
        }
        self.rest = &self.rest[c.len_utf8()..];
        Some(Ok(match c { '+' => Token::Plus, '-' => Token::Minus, '*' => Token::Times, '/' => Token::Over, '(' => Token::Open, ')' => Token::Close, _ => return Some(Err(c)) }))
    }
}
fn sum(t: &[Token]) -> Option<(f64, &[Token])> {
    let (mut v, mut t) = product(t)?;
    loop {
        match t {
            [Token::Plus, rest @ ..] => { let (w, r) = product(rest)?; v += w; t = r; }
            [Token::Minus, rest @ ..] => { let (w, r) = product(rest)?; v -= w; t = r; }
            _ => return Some((v, t)),
        }
    }
}
fn product(t: &[Token]) -> Option<(f64, &[Token])> {
    let (mut v, mut t) = atom(t)?;
    loop {
        match t {
            [Token::Times, rest @ ..] => { let (w, r) = atom(rest)?; v *= w; t = r; }
            [Token::Over, rest @ ..] => { let (w, r) = atom(rest)?; v /= w; t = r; }
            _ => return Some((v, t)),
        }
    }
}
fn atom(t: &[Token]) -> Option<(f64, &[Token])> {
    match t {
        [Token::Number(n), rest @ ..] => Some((*n, rest)),
        [Token::Minus, rest @ ..] => atom(rest).map(|(v, r)| (-v, r)),
        [Token::Open, rest @ ..] => match sum(rest)? { (v, [Token::Close, rest @ ..]) => Some((v, rest)), _ => None },
        _ => None,
    }
}
fn run(s: &str) -> Result<f64, &'static str> {
    let mut all = [Token::Open; 32];
    let mut n = 0;
    for t in (Lexer { rest: s }) { *all.get_mut(n).ok_or("too long")? = t.map_err(|_| "bad character")?; n += 1; }
    match sum(&all[..n]) { Some((v, [])) => Ok(v), Some(_) => Err("left over"), None => Err("syntax") }
}
struct Bits<const N: usize>([u64; N]);
impl<const N: usize> Bits<N> {
    const COUNT: usize = N * 64;
    const fn new() -> Self { Bits([0; N]) }
    fn set(&mut self, i: usize) { self.0[i / 64] |= 1 << (i % 64); }
    fn count(&self) -> u32 { self.0.iter().map(|w| w.count_ones()).sum() }
}
fn show<T: Debug, const N: usize>(x: [T; N]) { println!("{} {:?}", N, x); }
fn main() {
    for s in ["1 + 2 * 3", "(1+2)*3 - 4/8", "-(2.5*4)", "1 +", "2 $ 3", "1 2", ""].iter() { println!("{:?}", run(s)); }
    let mut sieve = Bits::<4>::new();
    for i in 2..Bits::<4>::COUNT { if (2..i).take_while(|d| d * d <= i).all(|d| i % d != 0) { sieve.set(i); } }
    println!("{} primes", sieve.count());
    let mut words = ["pear", "Apple", "fig", "Äpfel", "banana"];
    words.sort_unstable_by(|a, b| a.len().cmp(&b.len()).then(a.cmp(b)));
    show(words);
    words.sort_unstable();
    show(words);
    show("a=1;b=22;c".split(';').map(|p| { let mut kv = p.splitn(2, '='); (kv.next().unwrap(), kv.next().and_then(|v| v.parse::<u8>().ok())) }).fold([("", None); 3], |mut a, p| { a.rotate_left(1); a[2] = p; a }));
    let h = "hash me".bytes().fold(0xcbf29ce484222325u64, |h, b| (h ^ b as u64).wrapping_mul(0x100000001b3));
    println!("{} {:?}", h, u128::from(h).checked_mul(u128::MAX / 7));
}
