pub struct Roll(pub u32);
pub fn version() -> &'static str {
    env!("CARGO_PKG_VERSION")
}
pub fn place() -> &'static str {
    module_path!()
}
pub fn kind() -> &'static str {
    std::any::type_name::<Roll>()
}
