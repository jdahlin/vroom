// the levels of lints that #[allow] gives an item with commas in its generics,
// and other attributes and texts that real crates have
#![deny(unsafe_code)]
use std::fmt;

pub struct Pair<K, V>(K, V);

#[allow(unsafe_code)]
impl<K: Copy, V: Copy> Pair<K, V> {
    fn first(&self) -> K {
        unsafe { *(&self.0 as *const K) }
    }
}

#[allow(unsafe_code)]
fn second<K, V: Copy>(of: &Pair<K, V>) -> V {
    unsafe { *(&of.1 as *const V) }
}

// `deprecated` does nothing for an implementation
#[allow(useless_deprecated)]
#[deprecated(since = "1.0.0", note = "use Pair")]
impl<K: fmt::Display, V> fmt::Display for Pair<K, V> {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        self.0.fmt(f)
    }
}

fn main() {
    let p = Pair(1u8, 2u16);
    assert_eq!((p.first(), second(&p)), (1, 2));
    // NUL is a character to fill with
    println!("{p}{:\0<2}.", 5);
}
