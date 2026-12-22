// Read-only ZIP reader for the game's .pak archives (stored and deflate entries, ZIP64 aware).
// Ported from KCD2Trainer-SP (V1) src/trainer/pak/zip_reader.*, which reads the same Tables.pak,
// with two changes: the bytes come through an IByteSource (a file, or memory in tests), and every
// failure carries a reason instead of a bare nullopt. Opens files read-only with full sharing, so
// a running game keeps its own handles.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace kt::pak {

class IByteSource {
public:
    virtual ~IByteSource() = default;
    virtual std::uint64_t size() const = 0;
    // Exactly `count` bytes at `offset`, or false.
    virtual bool read(std::uint64_t offset, std::size_t count, std::uint8_t* out) const = 0;
};

class MemoryByteSource final : public IByteSource {
public:
    explicit MemoryByteSource(std::vector<std::uint8_t> bytes) : bytes_(std::move(bytes)) {}
    std::uint64_t size() const override { return bytes_.size(); }
    bool read(std::uint64_t offset, std::size_t count, std::uint8_t* out) const override;

private:
    std::vector<std::uint8_t> bytes_;
};

#ifdef _WIN32
// Opens `path` with FILE_SHARE_READ|WRITE|DELETE (never blocks the game). nullptr + why on failure.
std::unique_ptr<IByteSource> open_file_source(const std::wstring& path, std::string& why);
#endif

struct ZipEntry {
    std::string name;        // as stored
    std::string lower_name;  // lower-case ASCII, '\' turned into '/'
    std::uint64_t local_header_offset = 0;
    std::uint64_t compressed_size = 0;
    std::uint64_t size = 0;
    std::uint16_t method = 0;  // 0 stored, 8 deflate
    std::uint16_t flags = 0;
};

class ZipArchive {
public:
    bool open(std::unique_ptr<IByteSource> source, std::string& why);
    const std::vector<ZipEntry>& entries() const { return entries_; }
    const ZipEntry* find(std::string_view name) const;  // case-insensitive, '\' or '/'
    bool read_text(const ZipEntry& entry, std::string& out, std::string& why,
                   std::uint64_t max_size = 64ull << 20) const;

private:
    std::unique_ptr<IByteSource> source_;
    std::vector<ZipEntry> entries_;
};

std::string normalize_zip_name(std::string_view name);

}  // namespace kt::pak
