/* [temp.dep.type]/9: a member of a specialization whose template arguments
   depend on nothing is not dependent, though its class template declares
   it with a dependent type: string_type::size_type is a type name without
   typename (boost log's text_ipc_message_queue_backend). */
template <class T> struct str { typedef unsigned long size_type; };
template <class C> struct sink { typedef C char_type; typedef str<char_type> string_type; };
template <class Q> struct K : sink<char> {
    typedef sink<char> base_type;
    typedef base_type::char_type char_type;
    typedef base_type::string_type string_type;
    unsigned long f(Q q)
    {
        typedef typename Q::size_type size_type;
        const string_type::size_type size = 3;
        return size > static_cast<string_type::size_type>(size_type(q.n)) ? 1 : 0;
    }
};
struct Qt { typedef int size_type; int n; };
int main() { K<Qt> k; Qt q = {2}; return k.f(q) == 1 ? 0 : 1; }
