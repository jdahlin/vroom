/*
 * serialize.cpp: a job as bytes, and its keys (vroom/serialize.h).
 * Reading one back is a stub.
 *
 * A string or an array is its length and its elements, a variant its index and
 * its value, an optional whether it has one and which, so no two different jobs have the same bytes.
 */
#include "vroom/serialize.h"

#include <optional>
#include <type_traits>

#include "common/digest.h"
#include "job-fields.h"

namespace vroom
{

namespace
{

/* Appends each field whose effect is at most `last` */
class FieldWriter
{
  public:
    FieldWriter(common::Buffer &to, Effect last_effect)
        : bytes(&to), last(last_effect)
    {
    }

    template <class T> void operator()(Effect effect, const T &field)
    {
        if (effect <= last)
            write(field);
    }

    void write(std::string_view text)
    {
        write(uint64_t{text.size()});
        common::buffer_append(bytes, text.data(), text.size());
    }

  private:
    template <class T> void write(const T &value)
    {
        if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T>)
            common::buffer_append(bytes, &value, sizeof(value));
        else
            fields_visit(*this, value);
    }
    template <class T> void write(const common::VspanRange<const T> &array)
    {
        write(uint64_t{array.size()});
        for (const T &element : array)
            write(element);
    }
    template <class T> void write(const std::optional<T> &value)
    {
        write(value.has_value());
        if (value)
            write(*value);
    }
    void write(const LanguageOptions &language)
    {
        write(uint64_t{language.index()});
        alternative_write<0>(language);
    }
    /* (std::visit can throw, and libc++'s way to is not linked everywhere) */
    template <size_t I> void alternative_write(const LanguageOptions &language)
    {
        if (const auto *options = std::get_if<I>(&language))
            write(*options);
        else if constexpr (I + 1 < std::variant_size_v<LanguageOptions>)
            alternative_write<I + 1>(language);
    }

    common::Buffer *bytes;
    Effect last;
};

} // namespace

static uint64_t key_make(const CompileJob &job, std::string_view build,
                         Effect last)
{
    common::Buffer bytes = {};
    FieldWriter writer(bytes, last);
    writer.write(build);
    fields_visit(writer, job);
    const uint64_t key = common::digest_xxh3(bytes.p, bytes.n);
    common::buffer_release(&bytes);
    return key;
}

void compile_job_write(const CompileJob &job, common::Buffer &bytes)
{
    FieldWriter writer(bytes, Effect::Nothing);
    fields_visit(writer, job);
}

uint64_t compile_job_key(const CompileJob &job, std::string_view build)
{
    return key_make(job, build, Effect::AfterHeaders);
}

uint64_t prefix_key(const CompileJob &job, std::string_view build)
{
    return key_make(job, build, Effect::Everything);
}

uint64_t toolchain_key(const ToolchainRequest &request,
                       std::string_view directory)
{
    common::Buffer bytes = {};
    FieldWriter writer(bytes, Effect::Nothing);
    writer.write(directory);
    fields_visit(writer, request);
    const uint64_t key = common::digest_xxh3(bytes.p, bytes.n);
    common::buffer_release(&bytes);
    return key;
}

Status compile_job_read(common::VspanRange<const uint8_t> /*bytes*/,
                        Storage & /*storage*/, CompileJob & /*job*/,
                        Diagnostics &diagnostics)
{
    return unimplemented(diagnostics, "reading a job from bytes");
}

} // namespace vroom
