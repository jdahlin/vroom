#![feature(explicit_tail_calls)]
#![allow(incomplete_features)]

fn unit() {}
fn takes(_: &u8) {}
fn one() -> u8 {
    become 1;
}
fn added(a: u8, b: u8) -> u8 {
    become a + b;
}
fn other(_: u8) {
    become unit();
}
fn local(_: &u8) {
    let l = 1;
    become takes(&l);
}
fn closed() {
    become (|| ())();
}
fn referred() {
    become (&unit)();
}
extern "C" fn of_c() {
    become unit();
}
#[track_caller]
fn tracked() {
    become unit();
}
fn main() {
    let _ = || become unit();
}
