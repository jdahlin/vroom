// A value that numbers are compared with, as serde_json's.
pub struct Value(pub i64);
impl PartialEq<Value> for i32 {
    fn eq(&self, other: &Value) -> bool {
        i64::from(*self) == other.0
    }
}
