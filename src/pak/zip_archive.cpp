#include "pak/zip_archive.hpp"

#include <algorithm>
#include <cstring>

#include "pak/inflate.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace kt::pak {
namespace {

template <class T>
T get(const std::vector<std::uint8_t>& b, std::size_t o) {
    T v{};
    if (o + sizeof(T) <= b.size()) std::memcpy(&v, b.data() + o, sizeof(T));
    return v;
}

bool read_vec(const IByteSource& src, std::uint64_t offset, std::size_t size, std::vector<std::uint8_t>& out) {
    if (offset > src.size() || size > src.size() - offset) return false;  // check before allocating
    out.resize(size);
    if (size == 0) return true;
    return src.read(offset, size, out.data());
}

constexpr std::uint64_t kMaxCentralDirectory = 512ull << 20;
constexpr std::uint64_t kMaxEntries = 4'000'000;

}  // namespace

bool MemoryByteSource::read(std::uint64_t offset, std::size_t count, std::uint8_t* out) const {
    if (offset > bytes_.size() || count > bytes_.size() - offset) return false;
    if (count) std::memcpy(out, bytes_.data() + offset, count);
    return true;
}

#ifdef _WIN32
namespace {
class FileByteSource final : public IByteSource {
public:
    FileByteSource(HANDLE h, std::uint64_t size) : h_(h), size_(size) {}
    ~FileByteSource() override { CloseHandle(h_); }
    std::uint64_t size() const override { return size_; }
    bool read(std::uint64_t offset, std::size_t count, std::uint8_t* out) const override {
        std::size_t done = 0;
        while (done < count) {
            OVERLAPPED ov{};
            const std::uint64_t at = offset + done;
            ov.Offset = static_cast<DWORD>(at);
            ov.OffsetHigh = static_cast<DWORD>(at >> 32);
            const DWORD want = static_cast<DWORD>(std::min<std::size_t>(count - done, 1u << 30));
            DWORD got = 0;
            if (!ReadFile(h_, out + done, want, &got, &ov) || got == 0) return false;
            done += got;
        }
        return true;
    }

private:
    HANDLE h_;
    std::uint64_t size_;
};
}  // namespace

std::unique_ptr<IByteSource> open_file_source(const std::wstring& path, std::string& why) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        why = "cannot open file (Windows error " + std::to_string(GetLastError()) + ")";
        return nullptr;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size)) {
        why = "cannot read file size (Windows error " + std::to_string(GetLastError()) + ")";
        CloseHandle(h);
        return nullptr;
    }
    return std::make_unique<FileByteSource>(h, static_cast<std::uint64_t>(size.QuadPart));
}
#endif

std::string normalize_zip_name(std::string_view name) {
    std::string out(name);
    for (char& c : out) {
        if (c == '\\') c = '/';
        else if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

bool ZipArchive::open(std::unique_ptr<IByteSource> source, std::string& why) {
    entries_.clear();
    source_ = std::move(source);
    if (!source_) {
        why = "no data source";
        return false;
    }
    const IByteSource& src = *source_;
    const std::uint64_t file_size = src.size();
    if (file_size < 22) {
        why = "file too small to be a ZIP/PAK archive";
        return false;
    }
    const std::size_t tail = static_cast<std::size_t>(std::min<std::uint64_t>(file_size, 65557));
    std::vector<std::uint8_t> buf;
    if (!read_vec(src, file_size - tail, tail, buf)) {
        why = "cannot read the archive's end";
        return false;
    }
    std::size_t eocd = std::string::npos;
    for (std::size_t i = tail - 22 + 1; i-- > 0;) {
        if (get<std::uint32_t>(buf, i) == 0x06054b50) {
            eocd = i;
            break;
        }
    }
    if (eocd == std::string::npos) {
        why = "no ZIP end-of-central-directory record (not a PAK/ZIP archive, or truncated)";
        return false;
    }
    std::uint64_t count = get<std::uint16_t>(buf, eocd + 10);
    std::uint64_t cd_size = get<std::uint32_t>(buf, eocd + 12);
    std::uint64_t cd_offset = get<std::uint32_t>(buf, eocd + 16);
    if (eocd >= 20 && get<std::uint32_t>(buf, eocd - 20) == 0x07064b50) {  // ZIP64 locator
        const std::uint64_t z64 = get<std::uint64_t>(buf, eocd - 20 + 8);
        std::vector<std::uint8_t> rec;
        if (read_vec(src, z64, 56, rec) && get<std::uint32_t>(rec, 0) == 0x06064b50) {
            count = get<std::uint64_t>(rec, 32);
            cd_size = get<std::uint64_t>(rec, 40);
            cd_offset = get<std::uint64_t>(rec, 48);
        }
    }
    if (cd_size > kMaxCentralDirectory || cd_offset > file_size || cd_size > file_size - cd_offset) {
        why = "central directory lies outside the file (corrupt archive)";
        return false;
    }
    std::vector<std::uint8_t> cd;
    if (!read_vec(src, cd_offset, static_cast<std::size_t>(cd_size), cd)) {
        why = "cannot read the central directory";
        return false;
    }
    std::size_t p = 0;
    entries_.reserve(static_cast<std::size_t>(std::min(count, kMaxEntries)));
    while (p + 46 <= cd.size() && get<std::uint32_t>(cd, p) == 0x02014b50 && entries_.size() < kMaxEntries) {
        ZipEntry e;
        e.flags = get<std::uint16_t>(cd, p + 8);
        e.method = get<std::uint16_t>(cd, p + 10);
        e.compressed_size = get<std::uint32_t>(cd, p + 20);
        e.size = get<std::uint32_t>(cd, p + 24);
        const std::uint16_t name_len = get<std::uint16_t>(cd, p + 28);
        const std::uint16_t extra_len = get<std::uint16_t>(cd, p + 30);
        const std::uint16_t comment_len = get<std::uint16_t>(cd, p + 32);
        e.local_header_offset = get<std::uint32_t>(cd, p + 42);
        if (p + 46 + name_len + extra_len + comment_len > cd.size()) break;
        e.name.assign(reinterpret_cast<const char*>(cd.data() + p + 46), name_len);
        std::size_t x = p + 46 + name_len;
        const std::size_t x_end = x + extra_len;
        while (x + 4 <= x_end) {  // ZIP64 extra field: size, compressed, offset - only those that are 0xFFFFFFFF
            const std::uint16_t id = get<std::uint16_t>(cd, x), len = get<std::uint16_t>(cd, x + 2);
            if (id == 0x0001) {
                std::size_t q = x + 4;
                const std::size_t q_end = std::min(x + 4 + len, x_end);
                if (e.size == 0xFFFFFFFFu && q + 8 <= q_end) { e.size = get<std::uint64_t>(cd, q); q += 8; }
                if (e.compressed_size == 0xFFFFFFFFu && q + 8 <= q_end) { e.compressed_size = get<std::uint64_t>(cd, q); q += 8; }
                if (e.local_header_offset == 0xFFFFFFFFu && q + 8 <= q_end) e.local_header_offset = get<std::uint64_t>(cd, q);
            }
            x += 4 + len;
        }
        e.lower_name = normalize_zip_name(e.name);
        entries_.push_back(std::move(e));
        p += 46 + name_len + extra_len + comment_len;
    }
    if (entries_.empty()) {
        why = "the archive lists no entries";
        return false;
    }
    return true;
}

const ZipEntry* ZipArchive::find(std::string_view name) const {
    const std::string n = normalize_zip_name(name);
    for (const auto& e : entries_)
        if (e.lower_name == n) return &e;
    return nullptr;
}

bool ZipArchive::read_text(const ZipEntry& entry, std::string& out, std::string& why, std::uint64_t max_size) const {
    out.clear();
    if (!source_) {
        why = "archive not open";
        return false;
    }
    if (entry.flags & 1) {
        why = entry.name + ": encrypted entry";
        return false;
    }
    if (entry.method != 0 && entry.method != 8) {
        why = entry.name + ": unsupported compression method " + std::to_string(entry.method);
        return false;
    }
    if (entry.size > max_size || entry.compressed_size > max_size) {
        why = entry.name + ": entry too large (" + std::to_string(entry.size) + " bytes)";
        return false;
    }
    std::vector<std::uint8_t> header;
    if (!read_vec(*source_, entry.local_header_offset, 30, header) || get<std::uint32_t>(header, 0) != 0x04034b50) {
        why = entry.name + ": corrupt local header";
        return false;
    }
    const std::uint64_t data_offset =
        entry.local_header_offset + 30 + get<std::uint16_t>(header, 26) + get<std::uint16_t>(header, 28);
    std::vector<std::uint8_t> packed;
    if (!read_vec(*source_, data_offset, static_cast<std::size_t>(entry.compressed_size), packed)) {
        why = entry.name + ": corrupt entry (data outside the file)";
        return false;
    }
    if (entry.method == 0) {
        if (entry.size != entry.compressed_size) {
            why = entry.name + ": stored entry size mismatch (corrupt archive)";
            return false;
        }
        out.assign(packed.begin(), packed.end());
        return true;
    }
    out.resize(static_cast<std::size_t>(entry.size));
    if (!inflate_raw(packed.data(), packed.size(), reinterpret_cast<std::uint8_t*>(out.data()), out.size())) {
        out.clear();
        why = entry.name + ": corrupt deflate stream";
        return false;
    }
    return true;
}

}  // namespace kt::pak
