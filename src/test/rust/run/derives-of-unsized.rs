/* rust-run-needs: core */
/* A struct whose last field has no size of its own derives as others do */
use std::fmt::Debug;

#[derive(Debug, PartialEq, Eq, PartialOrd, Ord)]
struct Headed<T: ?Sized> {
    kind: u8,
    rest: T,
}

#[derive(Debug, PartialEq, PartialOrd)]
struct Placed<T: ?Sized>(u8, u32, T);

#[derive(Debug)]
struct Nested<T: ?Sized> {
    before: u64,
    inner: Placed<T>,
}

fn main() {
    let a: &Headed<[u8]> = &Headed { kind: 1, rest: [1, 2, 3] };
    let b: &Headed<[u8]> = &Headed { kind: 1, rest: [1, 2, 4, 5] };
    println!("{a:?} {} {} {:?} {:?}", a == b, a < b, a.cmp(b), a.partial_cmp(a));
    /* where an object's field is, its type decides */
    let c: &Headed<dyn Debug> = &Headed { kind: 7, rest: "text" };
    let d: &Headed<dyn Debug> = &Headed { kind: 8, rest: 0x1234_5678_u64 };
    println!("{c:?} {d:?}");
    let e: &Nested<dyn Debug> = &Nested { before: 5, inner: Placed(7, 8, [1u16, 2]) };
    println!("{e:#?}");
    let f: &Placed<str> = Placed(1, 2, []).as_text();
    println!("{f:?} {}", f == f);
}

impl Placed<[u8; 0]> {
    fn as_text(&self) -> &Placed<str> {
        let bytes: &Placed<[u8]> = self;
        unsafe { &*(bytes as *const Placed<[u8]> as *const Placed<str>) }
    }
}
