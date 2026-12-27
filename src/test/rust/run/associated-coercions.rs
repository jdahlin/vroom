// an argument is coerced to an associated type that is known only once the
// other arguments are: &&str to &str, &[T; n] to &[T]
trait Part<S: ?Sized> {
    type Of: ?Sized;
    fn part(self, of: &S) -> Option<&Self::Of>;
}
impl Part<str> for usize {
    type Of = str;
    fn part(self, of: &str) -> Option<&str> {
        if self < of.len() { Some("part") } else { None }
    }
}
impl Part<[u8]> for usize {
    type Of = [u8];
    fn part(self, of: &[u8]) -> Option<&[u8]> {
        if self < of.len() { Some(&of[self..]) } else { None }
    }
}
fn part<S: ?Sized, P: Part<S>>(of: &S, p: P) -> Option<&P::Of> {
    p.part(of)
}
fn either<'a>(s: &'a str, i: usize) -> &'a str {
    part(s, i).unwrap_or(&s)
}
fn numbers<'a>(s: &'a [u8], i: usize) -> &'a [u8] {
    part(s, i).unwrap_or(&[7, 8])
}
fn main() {
    println!("{} {}", either("whole", 2), either("whole", 9));
    println!("{:?} {:?}", numbers(&[1, 2, 3], 1), numbers(&[1, 2, 3], 5));
}
