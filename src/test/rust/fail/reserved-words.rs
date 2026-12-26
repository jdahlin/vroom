/* The words that are kept for later are no names, but `r#` makes them some */
fn abstract() {}
struct Become;
mod r#final { pub fn r#virtual() {} }
fn c() { let r#typeof = 1; r#final::r#virtual(); }
fn main() {}
