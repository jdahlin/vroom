// with generic_const_exprs only what a call decides is not seen
#![feature(generic_const_exprs)]
#![allow(incomplete_features)]

const fn size<'a: 'a>() -> usize {
    3
}

struct Early<'a>(&'a u8, [u8; size::<'a>()]);

fn late<'a>(_: &'a u8) {
    let _: [u8; size::<'a>()];
    let _ = [0; size::<'a>()];
    let _: [u8; size::<'missing>()];
}

fn main() {}
