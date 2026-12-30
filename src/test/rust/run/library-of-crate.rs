/* rust-run-needs: std */
/* rust-run-edition: 2021 */
/* the library's own code is as it is without the crate's impls, which would
   make what `borrow()` gives in `join` unclear; and what it is covariant in */
use std::borrow::{Borrow, Cow};
use std::collections::BTreeSet;
use std::path::{Path, PathBuf};
struct Text([u8]);
impl Borrow<Text> for [u8; 3] {
    fn borrow(&self) -> &Text { unsafe { &*(&self[..] as *const [u8] as *const Text) } }
}
#[derive(PartialEq, Eq, PartialOrd, Ord, Debug)]
struct Byte(u8);
impl Borrow<Byte> for Vec<Byte> { fn borrow(&self) -> &Byte { &self[0] } }
fn shared(a: &BTreeSet<Cow<'_, [u8]>>, b: &BTreeSet<Cow<'_, [u8]>>) -> usize {
    a.union(b).count() * 10 + a.intersection(b).count()
}
fn main() {
    let v: Vec<&str> = vec!["a", "b"];
    println!("{} {}", v.join(", "), ["c", "d"].concat());
    println!("{:?}", [vec![1u8], vec![2, 3]].join(&0));
    let t: &Text = [1u8, 2, 3].borrow();
    println!("{}", t.0.len());
    let a = vec![Cow::Borrowed(&[1u8][..]), Cow::Borrowed(&[2][..])].into_iter().collect::<BTreeSet<_>>();
    let b = vec![Cow::Owned(vec![2u8])].into_iter().collect::<BTreeSet<_>>();
    println!("{}", shared(&a, &b));
    let (p, q) = (PathBuf::from("a"), Path::new("b"));
    println!("{} {} {}", p == q, p < q, q > p);
}
