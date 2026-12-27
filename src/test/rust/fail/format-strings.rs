// format strings that are none, or not for their arguments
fn missing() { println!("{} {}", 1); }
fn missing_position() { println!("{0} {2}", 1, 2); }
fn unused() { println!("{}", 1, 2); }
fn unused_name() { println!("{}", 1, name = 2); }
fn unknown_type() { println!("{:q}", 1); }
fn unmatched() { println!("a } b"); }
fn unclosed() { println!("{:5", 1); }
fn too_wide() { println!("{:99999999}", 1); }
fn no_literal() { let s = "x"; print!(s); }
fn main() {}
