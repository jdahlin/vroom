/* [abi:class-types], [impl.clang]: Apple's "POD for the purpose of layout" is
 * C++11's, a trivial standard-layout class, where Linux's is C++03's: private
 * members keep the tail padding, a constructor written `= default` for copies
 * alone does not.  A packed class packs a member of every class, on Linux not
 * one that is no POD.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O1
 * FLAGS: -std=c++20
 * MATCH: __Z15private_membersv: \tmovz?\t[wx]0, #(0xc|12)\n
 * MATCH: __Z12copy_defaultv: \tmovz?\t[wx]0, #(0x)?8\n
 * MATCH: __Z15default_membersv: \tmovz?\t[wx]0, #(0x)?8\n
 * MATCH: __Z17derived_from_podsv: \tmovz?\t[wx]0, #(0xc|12)\n
 * MATCH: __Z14packed_non_podv: \tmovz?\t[wx]0, #(0xa|10)\n
 * MATCH: __Z16packed_alignmentv: \tmovz?\t[wx]0, #(0x)?1\n
 */
class PrivateMembers {
    int a;
    char b;
};
struct CopyDefault {
    CopyDefault(const CopyDefault &) = default;
    int a;
    char b;
};
struct DefaultMembers {
    int a = 1;
    char b = 2;
};
struct Pod {
    int a;
    char b;
};
struct FromPod : Pod {
};
template <class T> struct After : T {
    char next;
};
template <class T> struct __attribute__((packed)) Packed {
    char first;
    T member;
    char last;
};
struct Constructed {
    Constructed();
    int a;
    char b;
};

unsigned long private_members()
{
    return sizeof(After<PrivateMembers>);
}
unsigned long copy_default()
{
    return sizeof(After<CopyDefault>);
}
unsigned long default_members()
{
    return sizeof(After<DefaultMembers>);
}
unsigned long derived_from_pods()
{
    return sizeof(After<FromPod>);
}
unsigned long packed_non_pod()
{
    return sizeof(Packed<Constructed>);
}
unsigned long packed_alignment()
{
    return alignof(Packed<Constructed>);
}
