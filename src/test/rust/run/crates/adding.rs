/* gives `String + _` a second impl, which only who names this crate knows */
pub struct Smart(pub String);
impl std::ops::Add<Smart> for String {
    type Output = Self;
    fn add(self, other: Smart) -> String {
        self + other.0.as_str()
    }
}
