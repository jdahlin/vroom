/*
 * serialize.cpp: the bytes that keys are digests of (vroom/serialize.h).
 *
 * A string or an array is its length and its elements, a variant its index and
 * its value, an optional whether it has one and which, so no two different jobs have the same bytes.
 */
#include "vroom/serialize.h"

#include <optional>
#include <string.h>
#include <type_traits>

#include "common/buffer.h"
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

/* The reverse of a FieldWriter that writes every field */
class FieldReader
{
  public:
    FieldReader(std::string_view from, Storage &arrays)
        : left(from), storage(arrays)
    {
    }

    /* (the visit shows fields as const; those here are of the caller's job) */
    template <class T> void operator()(Effect /*effect*/, const T &field)
    {
        read(const_cast<T &>(field));
    }
    /* every byte was a field's */
    bool is_whole() const
    {
        return !failed && left.empty();
    }

  private:
    template <class T> void read(T &value)
    {
        if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T>) {
            const std::string_view bytes = take(sizeof(value));
            if (!failed)
                memcpy(&value, bytes.data(), sizeof(value));
        } else {
            fields_visit(*this, value);
        }
    }
    void read(std::string_view &text)
    {
        text = take(count_read());
    }
    template <class T> void read(common::VspanRange<const T> &array)
    {
        List<T> elements;
        for (uint64_t n = count_read(); n && !failed; n--) {
            T element{};
            read(element);
            elements.push_back(element);
        }
        array = storage.array_copy<T>(elements);
    }
    template <class T> void read(std::optional<T> &value)
    {
        bool has_value = false;
        read(has_value);
        value.reset();
        if (has_value)
            read(value.emplace());
    }
    void read(LanguageOptions &language)
    {
        alternative_read<0>(count_read(), language);
    }
    template <size_t I>
    void alternative_read(uint64_t index, LanguageOptions &language)
    {
        if (index == I)
            read(language.emplace<I>());
        else if constexpr (I + 1 < std::variant_size_v<LanguageOptions>)
            alternative_read<I + 1>(index, language);
        else
            failed = true;
    }
    uint64_t count_read()
    {
        uint64_t count = 0;
        read(count);
        return count;
    }
    std::string_view take(uint64_t size)
    {
        failed = failed || size > left.size();
        if (failed)
            return {};
        const std::string_view bytes = left.substr(0, size);
        left.remove_prefix(size);
        return bytes;
    }

    std::string_view left;
    Storage &storage;
    bool failed = false;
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

uint64_t compile_job_key(const CompileJob &job, std::string_view build)
{
    return key_make(job, build, Effect::AfterHeaders);
}

uint64_t prefix_key(const CompileJob &job, std::string_view build)
{
    return key_make(job, build, Effect::Everything);
}

void job_write(const CompileJob &job, common::Buffer &bytes)
{
    FieldWriter writer(bytes, Effect::Nothing);
    fields_visit(writer, job);
}

bool job_read(std::string_view bytes, Storage &storage, CompileJob &job)
{
    FieldReader reader(bytes, storage);
    fields_visit(reader, job);
    return reader.is_whole();
}

uint64_t codegen_key(const CompileJob &job)
{
    CodegenOptions codegen = job.codegen;
    codegen.settings.debug.directory = {}; /* (where, not how) */
    const auto *cxx = std::get_if<CxxOptions>(&job.source.language);
    common::Buffer bytes = {};
    FieldWriter writer(bytes, Effect::Nothing);
    fields_visit(writer, job.target);
    fields_visit(writer, codegen);
    fields_visit(writer, job.inspection.vir);
    /* C's functions and C++'s may meet, but not those that no exception passes
       and those that one may; nor Rust's: its alias tags and personality are
       its own */
    writer(Effect::Everything, cxx && !cxx->exceptions);
    writer(Effect::Everything,
           std::holds_alternative<RustOptions>(job.source.language));
    const uint64_t key = common::digest_xxh3(bytes.p, bytes.n);
    common::buffer_release(&bytes);
    return key;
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

} // namespace vroom
