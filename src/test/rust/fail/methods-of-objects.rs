/* What an impl gives `dyn T` and what T has are both its own */
trait T { fn foo(&self) -> u8; fn bar(&self) -> u8 { 1 } }
trait U: T {}
impl dyn T { fn foo(&self) -> u8 { 1 } fn own(&self) -> u8 { self.bar() } }
impl dyn U { fn bar(&mut self) -> u8 { 1 } fn foo(&self) {} }
impl T for i32 { fn foo(&self) -> u8 { 2 } }
impl U for i32 {}
fn main() { let x: &dyn T = &0; x.own(); x.foo(); <dyn T>::foo(x); T::foo(x); let y: &mut dyn U = &mut 0; y.bar(); y.foo(); }
