/* a statement that a macro has matched is no item, and no later rule is tried */
macro_rules! k { ($i:item) => {}; ($s:stmt) => {}; }
macro_rules! j { ($s:stmt) => { k!{$s} }; }
j! { let x = 1 }
fn main() {}
