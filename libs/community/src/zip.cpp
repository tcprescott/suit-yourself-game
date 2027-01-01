#include "zip.h"

#include <algorithm>
#include <fstream>

#include <miniz.h>

namespace community {
namespace {

std::size_t readArchive(void* opaque, mz_uint64 offset, void* buffer, std::size_t size) {
    auto& in = *static_cast<std::ifstream*>(opaque);
    in.clear();
    in.seekg(static_cast<std::streamoff>(offset));
    in.read(static_cast<char*>(buffer), static_cast<std::streamsize>(size));
    return static_cast<std::size_t>(in.gcount());
}

struct Output {
    std::ofstream file;
    std::uint64_t size;
    const std::atomic<bool>& cancel;
};

std::size_t writeOutput(void* opaque, mz_uint64 offset, const void* buffer, std::size_t size) {
    auto& out = *static_cast<Output*>(opaque);
    if (out.cancel || offset + size > out.size) return 0;
    out.file.write(static_cast<const char*>(buffer), static_cast<std::streamsize>(size));
    return out.file ? size : 0;
}

struct Reader {
    mz_zip_archive zip{};
    bool open = false;
    ~Reader() {
        if (open) mz_zip_reader_end(&zip);
    }
};

} // namespace

std::string unzip(const std::filesystem::path& archive, const ZipLimits& limits,
                  const std::function<std::filesystem::path(const std::string&)>& where, const std::atomic<bool>& cancel) {
    const std::string bad = "The file is damaged or no .zip file.";
    std::error_code error;
    const auto size = std::filesystem::file_size(archive, error);
    std::ifstream in(archive, std::ios::binary);
    if (error || !in) return bad;
    Reader reader;
    reader.zip.m_pRead = readArchive;
    reader.zip.m_pIO_opaque = &in;
    if (!mz_zip_reader_init(&reader.zip, size, 0)) return bad;
    reader.open = true;
    const mz_uint count = mz_zip_reader_get_num_files(&reader.zip);
    if (count > limits.files) return "The .zip file holds too many files.";
    std::uint64_t total = 0;
    for (mz_uint i = 0; i < count; ++i) {
        if (cancel) return kCancelled;
        mz_zip_archive_file_stat stat;
        if (!mz_zip_reader_file_stat(&reader.zip, i, &stat)) return bad;
        if (stat.m_is_directory) continue;
        std::string name = stat.m_filename;
        std::replace(name.begin(), name.end(), '\\', '/');
        const std::filesystem::path target = where(name);
        if (target.empty()) continue;
        if (stat.m_is_encrypted || !stat.m_is_supported) return "The .zip file is of a kind that can't be read.";
        if (stat.m_uncomp_size > limits.bytes - total) return "The .zip file holds too much.";
        total += stat.m_uncomp_size;
        std::filesystem::create_directories(target.parent_path(), error);
        Output out{std::ofstream(target, std::ios::binary), stat.m_uncomp_size, cancel};
        const bool good = out.file && mz_zip_reader_extract_to_callback(&reader.zip, i, writeOutput, &out, 0);
        const bool wrote = static_cast<bool>(out.file);
        out.file.close();
        if (cancel) return kCancelled;
        if (!wrote || out.file.fail()) return "The files can't be saved. The disk may be full.";
        if (!good) return bad;
    }
    return {};
}

} // namespace community
