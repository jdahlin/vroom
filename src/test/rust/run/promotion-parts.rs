// references that live as long as the program, to values that are made from
// parts of constants whose types have destructors
struct D(i32);
impl Drop for D {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}
struct P {
    a: u32,
    b: u32,
}
const Q: P = P { a: 1, b: 2 };
struct O {
    o: Option<D>,
    n: i32,
    m: i32,
}
const NONE: O = O {
    o: None,
    n: 1,
    m: 3,
};
const FULL: O = O {
    o: Some(D(5)),
    n: 1,
    m: 4,
};
const K: (Option<D>, u32) = (None, 5);
const L: [((u8, Option<D>), u32); 3] = [((1, None), 5), ((2, Some(D(7))), 6), ((3, None), 8)];
struct Empty;
enum One {
    A,
}
const Z: (([D; 0],), u32) = {
    let a = (([],), 5);
    a
};
const Y: ((Empty, One, [D; 0]), Option<D>, u32) = {
    let a = ((Empty, One::A, []), None, 9);
    a
};

fn base() -> &'static P {
    &P { a: 7, ..Q }
}
fn base_with_destructor() -> &'static O {
    &O { n: 7, ..NONE }
}
fn field() -> &'static (Option<D>, u32) {
    &(K.0, 7)
}
fn array() -> &'static [Option<D>; 2] {
    &[K.0, None]
}
fn no_bytes() -> &'static (([D; 0],), u32) {
    &Z
}
fn more_without_bytes() -> &'static ((Empty, One, [D; 0]), Option<D>, u32) {
    &Y
}

trait Number {
    const V: u32;
}
struct A;
struct B;
impl Number for A {
    const V: u32 = 1;
}
impl Number for B {
    const V: u32 = 2;
}
struct W<T>(T);
impl<T: Number> W<T> {
    const C: u32 = const {
        let x = T::V * 3;
        x
    };
    const P: (Option<D>, u32) = const {
        let x = (None, T::V);
        x
    };
    fn whole() -> &'static (Option<D>, u32) {
        &Self::P
    }
    fn parts() -> &'static (Option<D>, u32, u32) {
        &(Self::P.0, Self::P.1, Self::C)
    }
}

#[inline(never)]
fn overwrite() -> u32 {
    let a = [9u32; 256];
    let mut sum = 0;
    for x in &a {
        sum += *x;
    }
    sum
}

fn main() {
    let (p, o, f, a) = (base(), base_with_destructor(), field(), array());
    let (z, y) = (no_bytes(), more_without_bytes());
    let (wa, wb) = (W::<A>::whole(), W::<B>::whole());
    let (pa, pb) = (W::<A>::parts(), W::<B>::parts());
    println!("{}", overwrite());
    println!("{} {}", p.a, p.b);
    println!("{} {} {}", o.n, o.m, o.o.is_none());
    println!("{} {}", f.1, f.0.is_none());
    println!("{} {}", a[0].is_none(), a[1].is_none());
    println!("{} {} {}", z.1, y.2, y.1.is_none());
    println!("{} {} {} {} {} {}", wa.1, wb.1, pa.1, pa.2, pb.1, pb.2);
    {
        let r = &O { n: 7, ..FULL };
        println!("{} {}", r.n, r.m);
    }
    {
        let r = &O { o: None, ..FULL };
        println!("{} {}", r.n, r.m);
    }
    println!("{}", L[1].0.0);
    let r = &(L[1].1, L[2].0.0);
    println!("{} {}", r.0, r.1);
    let e = &(K.0, L[2].1);
    println!("{} {}", e.1, e.0.is_none());
}
