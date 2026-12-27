/* rust-run-needs: core */
/* rust-run-edition: 2021 */
/* What a reference that is still used later forbids (Rust's RFC 2094): E0373,
   E0499 to E0506, E0515, E0597, E0713 and E0716. */
#![allow(unused, dead_code)]

struct Holds<'a> {
    text: &'a mut u8,
    other: u8,
}
struct Loud(u8);
impl Drop for Loud {
    fn drop(&mut self) {}
}
struct Tells<'a>(&'a Loud);
impl<'a> Drop for Tells<'a> {
    fn drop(&mut self) {}
}
fn first<'a>(a: &'a u8, b: &u8) -> &'a u8 {
    a
}
fn keep<T>(_: T) {}
fn make() -> Loud {
    Loud(1)
}
impl Loud {
    fn part(&self) -> &u8 {
        &self.0
    }
    fn change(&mut self) -> &mut u8 {
        &mut self.0
    }
    fn set(&mut self, to: u8) {}
}

fn uses() {
    let mut x = 1;
    let r = &mut x;
    keep(x);
    x += 1;
    *r = 2;
    let mut x = 1;
    let r = &x;
    let m = &mut x;
    keep(r);
    let r = &mut x;
    let s = &x;
    *r = 3;
    let r = &mut x;
    let s = &mut x;
    *r = 3;
    let r = &x;
    x = 4;
    keep(r);
    let l = Loud(1);
    let r = &l;
    keep(l);
    keep(r);
}

fn parts(mut both: (Loud, Loud), mut many: [u8; 4]) {
    let a = &mut both.0;
    let b = &mut both.1;
    let whole = &both;
    a.0 = b.0;
    let a = &mut many[0];
    let b = &mut many[1];
    *a = *b;
    let [a, .., b] = &mut many;
    *a = *b;
    many[0] = *a;
}

fn calls(mut l: Loud, other: u8) {
    let r = l.part();
    l.set(1);
    keep(r);
    l.set(l.0);
    l.set(*l.change());
    let r = {
        let y = 2;
        first(&other, &y)
    };
    keep(r);
    let r = {
        let y = 2;
        first(&y, &other)
    };
    keep(r);
}

fn ends() {
    let r;
    {
        let inner = 1;
        r = &inner;
    }
    keep(r);
    let t = make().part();
    keep(t);
    let t = make().0;
    let kept = &make();
    keep(kept);
    let first;
    let second = Loud(2);
    first = Tells(&second);
}

fn gives<'a>(x: &'a u8) -> &'a u8 {
    let y = *x;
    if y > 2 {
        return make().part();
    }
    first(&y, x)
}
fn own<'a>(x: &'a u8) -> &'a u8 {
    let y = *x;
    &y
}
fn behind<'a>(l: Tells<'a>, h: Holds<'a>) -> &'a u8 {
    if h.other > 1 {
        return &l.0.0;
    }
    h.text
}

fn loops(mut list: [Loud; 2], x: &mut u8) {
    let mut kept: [Option<&mut u8>; 2] = [None, None];
    for i in 0..2 {
        kept[i] = Some(&mut *x);
    }
    let mut last = None;
    let mut l = Loud(1);
    while l.0 > 0 {
        keep(last);
        last = Some(&l);
        l.0 = 0;
    }
}

fn closures() -> impl Fn() -> u8 {
    let mut x = 1;
    let mut add = || x += 1;
    keep(x);
    add();
    let show = || x;
    x = 2;
    show();
    || x
}

fn matches(mut l: (u8, Option<Loud>)) {
    let r = &mut l.1;
    match l {
        (1, None) => {}
        _ => {}
    }
    keep(r);
    match l.1 {
        Some(ref mut a) => {
            l.1 = None;
            a.0 = 1;
        }
        None => l.1 = None,
    }
}

/* what is not promoted: it is dropped, may change, is called or may panic */
fn dropped() -> &'static Option<Loud> {
    &Some(Loud(1))
}
const CELL: core::cell::Cell<u8> = core::cell::Cell::new(1);
fn changed() -> &'static core::cell::Cell<u8> {
    &CELL
}
const LOUD: Loud = Loud(1);
fn constant() -> &'static Loud {
    &LOUD
}
fn mutable() -> &'static mut [u8; 1] {
    &mut [1]
}
fn called() -> &'static Loud {
    &make()
}
fn fails() -> &'static u8 {
    &(1 / 0)
}
fn joined(which: bool) -> &'static u8 {
    &if which { 1 } else { 2 }
}

fn main() {}
