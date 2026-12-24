// paths and visibility
mod bank {
    pub struct Account { balance: i64, pub owner: u8 }
    pub struct Sealed(u8, pub u8);
    impl Account {
        pub fn new() -> Account { Account { balance: 1, owner: 0 } }
        fn audit(&self) -> i64 { self.balance }
    }
    fn vault() {}
    mod safe { pub fn open() {} pub(super) fn drill() {} }
    pub mod desk { pub(in crate::bank) fn drawer() {} }
    pub trait Audited { fn check(&self) -> bool { true } }
    impl Audited for u8 {}
}
mod first { pub fn both() {} }
mod second { pub fn both() {} }
mod inside { pub(crate) fn given() {} pub fn far() { super::super::up(); super::first::both(); } }
use first::*;
use second::*;
fn main() {
    let a = bank::Account::new();
    a.balance;
    a.audit();
    a.owner;
    bank::Account { balance: 2, owner: 1 };
    bank::Sealed(1, 2);
    bank::safe::open();
    bank::desk::drawer();
    bank::absent();
    bank::absent::deeper();
    let x: bank::Lost = 1;
    7u8.check();
    both();
}
