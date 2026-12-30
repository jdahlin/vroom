// it knows dice's old version only, and has a module called as a crate it does not use
mod fresh {
    pub fn name() -> &'static str {
        "a module"
    }
}
use fresh::name;
pub fn roll() -> dice::Roll {
    dice::Roll(70000)
}
pub fn told() -> String {
    format!("{} {}", ::dice::version(), name())
}
pub const NONE: Option<&str> = option_env!("CARGO_PKG_VERSION");
pub fn place() -> String {
    format!("{} {}", dice::place(), module_path!())
}
pub fn kind() -> &'static str {
    dice::kind()
}
