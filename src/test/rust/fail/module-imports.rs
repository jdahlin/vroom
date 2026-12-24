// `use`: what cannot be named, or given on
mod bank {
    pub struct Account { balance: i64, pub owner: u8 }
    pub struct Sealed(u8, pub u8);
    impl Account {
        pub fn new() -> Account { Account { balance: 1, owner: 0 } }
        fn audit(&self) -> i64 { self.balance }
    }
    fn vault() {}
    mod vault {}
    mod safe { pub fn open() {} pub(super) fn drill() {} }
    pub mod desk { pub(in crate::bank) fn drawer() {} }
    pub trait Audited { fn check(&self) -> bool { true } }
    impl Audited for u8 {}
}
mod first { pub fn both() {} }
mod second { pub fn both() {} }
use bank::missing;
use nowhere::thing;
use bank::vault;
use bank::Account as Twice;
use bank::Sealed as Twice;
pub use inside::given;
mod inside { pub(crate) fn given() {} pub fn far() {  } }
use first::*;
use second::*;
fn main() {}
