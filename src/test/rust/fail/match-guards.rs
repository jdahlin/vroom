/* a match's guard does not move what the pattern binds, nor change what tells
   which arm it is */
#![allow(unused)]

struct Text(u8);
enum Maybe<T> {
    Some(T),
    None,
}
use Maybe::*;

fn gone<T>(value: T) -> bool {
    false
}
fn moved(x: Maybe<Text>) {
    match x {
        Some(v) if gone(v) => (),
        Some(v) => (),
        None => (),
    }
}
fn moved_by_closure(x: Maybe<Text>) {
    match x {
        Some(v) if (|| gone(v))() => (),
        Some(v) => (),
        None => (),
    }
}
fn assigned(mut x: Maybe<u8>) {
    match x {
        None => (),
        _ if { x = None; false } => (),
        Some(v) => (),
    }
}
fn borrowed(mut x: Maybe<u8>) {
    match x {
        None => (),
        _ if gone(&mut x) => (),
        Some(v) => (),
    }
}
fn part(mut x: (u8, u8)) {
    match x {
        (1, _) => (),
        _ if { x.1 = 3; false } => (),
        _ if { x.0 = 3; false } => (),
        _ => (),
    }
}
fn behind(x: &mut &Maybe<u8>) {
    match **x {
        None => (),
        _ if { *x = &None; false } => (),
        Some(_) => (),
    }
}
fn outer(n: u8, x: Text) {
    match n {
        1 | 2 if gone(x) => (),
        _ => (),
    }
}
fn main() {}
