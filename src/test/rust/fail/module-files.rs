// modules whose file is not there, and a visibility that names no module around
mod gone;
#[path = "nowhere/else.rs"]
mod elsewhere;
#[path = "module-files.rs"]
mod myself;
mod outer { pub mod inner { pub(in crate::nowhere) fn x() {} } }
fn main() {}
