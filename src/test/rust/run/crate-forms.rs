// forms that crates on crates.io use, each refused or worse before
use std::fmt;

// `cfg` on an argument, an element, a field's value, an arm, and what is in it
fn sum(a: u32, #[cfg(not(all()))] b: Missing, c: u32) -> u32 {
    a + c
}
fn configured(n: u32) -> u32 {
    let list = [
        1,
        #[cfg(not(all()))]
        missing::f(),
        #[cfg(all())]
        2,
        3,
    ];
    let pair = (
        #[cfg(not(all()))]
        {
            use missing::Trait;
            0
        },
        list.len() as u32,
        5,
    );
    match n {
        #[cfg(not(all()))]
        0 => {
            use missing::Trait;
            n.missing()
        }
        _ => sum(
            pair.0,
            #[cfg(not(all()))]
            missing,
            pair.1,
        ),
    }
}

// a pointer to a function for any lifetime
struct Custom(for<'a, 'b> fn(&'a [u32], &'b u32) -> &'a [u32]);
fn after<'a>(list: &'a [u32], n: &u32) -> &'a [u32] {
    &list[*n as usize..]
}
fn apply(f: for<'a> fn(&'a u32) -> &'a u32, x: &u32) -> u32 {
    *f(x)
}
fn same(x: &u32) -> &u32 {
    x
}
#[derive(Clone, Copy)]
enum Splitter {
    None,
    With(fn(&u32) -> u32),
}

// a `where` clause on a type of the impl's own parameter
trait Array {
    type Item;
    fn first(&self) -> &Self::Item;
}
impl<T> Array for [T; 2] {
    type Item = T;
    fn first(&self) -> &T {
        &self[0]
    }
}
struct Small<A: Array>(A);
impl<A: Array, B: Array> PartialEq<Small<B>> for Small<A>
where
    A::Item: PartialEq<B::Item>,
{
    fn eq(&self, other: &Small<B>) -> bool {
        *self.0.first() == *other.0.first()
    }
}
// (nothing uses it: it is checked, with no type for A)
struct Heap<A: Array> {
    items: [Option<A::Item>; 2],
}
impl<A: Array> fmt::Debug for Heap<A>
where
    A::Item: fmt::Debug,
{
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        for item in &self.items {
            if let Some(x) = item {
                x.fmt(f)?;
            }
        }
        Ok(())
    }
}

// a closure whose parameters the struct's bounds say
struct Guard<'a, T, F>
where
    F: FnMut(&u32, &mut &'a mut T),
{
    value: &'a mut T,
    data: u32,
    f: F,
}
impl<'a, T, F> Drop for Guard<'a, T, F>
where
    F: FnMut(&u32, &mut &'a mut T),
{
    fn drop(&mut self) {
        (self.f)(&self.data, &mut self.value)
    }
}
struct Called<F: Fn(&[u32]) -> u32>(F);

// `p as _` is what is wanted
struct Bytes([u8; 4]);
impl Bytes {
    fn pointer(&self) -> *const i8 {
        self.0.as_ptr() as _
    }
}

// an expression with an attribute, handed on by a macro (bitflags)
macro_rules! safe {
    ($(#[$i:ident $($a:tt)*])* { $e:expr }) => {
        $(#[$i $($a)*])*
        {
            $e
        }
    };
}
struct Flag(u32);
const FLAGS: &[Flag] = &[
    safe!({
        #[allow(deprecated, unused)]
        Flag(1)
    }),
    safe!(#[allow(unused)] { Flag(2) }),
];

fn main() {
    println!("{} {}", FLAGS[0].0, FLAGS[1].0);
    println!("{}", configured(0));
    let c = Custom(after);
    println!("{} {}", (c.0)(&[1, 2, 3], &1)[0], apply(same, &4));
    let s = Splitter::With(|x| *x + 1);
    let t = s.clone();
    if let (Splitter::With(f), Splitter::With(g)) = (s, t) {
        println!("{} {}", f(&1), g(&2));
    }
    println!("{}", Small([1, 2]) == Small([1, 3]));
    let mut n = 1;
    {
        let mut guard = Guard {
            value: &mut n,
            data: 7,
            f: |&data, value| **value += data,
        };
        guard.data += 1;
    }
    println!("{n} {}", Called(|list| list[1]).0(&[5, 6]));
    println!("{}", unsafe { *Bytes([1, 255, 3, 4]).pointer().add(1) });
}
