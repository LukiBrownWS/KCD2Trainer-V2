#include "test.hpp"

#include "pak/zip_archive.hpp"
#include "zip_builder.hpp"

using kt::pak::MemoryByteSource;
using kt::pak::ZipArchive;
using namespace kt_test;

namespace {
// Raw deflate (zlib, wbits=-15) of: R"(<ItemClasses version="8"><Food Id="a" Name="apple"/></ItemClasses>)" x3,
// generated with Python's zlib for this test.
const std::vector<std::uint8_t> kDeflated = {
    0xb3, 0xf1, 0x2c, 0x49, 0xcd, 0x75, 0xce, 0x49, 0x2c, 0x2e, 0x4e, 0x2d, 0x56, 0x28, 0x4b, 0x2d,
    0x2a, 0xce, 0xcc, 0xcf, 0xb3, 0x55, 0xb2, 0x50, 0xb2, 0xb3, 0x71, 0xcb, 0xcf, 0x4f, 0x51, 0xf0,
    0x4c, 0xb1, 0x55, 0x4a, 0x54, 0x52, 0xf0, 0x4b, 0xcc, 0x4d, 0x05, 0x32, 0x0a, 0x0a, 0x72, 0x52,
    0x95, 0xf4, 0xed, 0x6c, 0xf4, 0x91, 0x34, 0xd9, 0xd9, 0x0c, 0x02, 0x13, 0x00};
const std::string kPlain = R"(<ItemClasses version="8"><Food Id="a" Name="apple"/></ItemClasses>)";
}  // namespace

TEST(zip_reads_stored_and_deflated_entries) {
    auto zip = build_zip({{"Libs\\Tables\\item\\item.xml", bytes_of("hello"), 0},
                          {"Libs/Tables/item/item__dlc.xml", kDeflated, 8, static_cast<std::uint32_t>(kPlain.size() * 3)}});
    ZipArchive z;
    std::string why;
    CHECK(z.open(std::make_unique<MemoryByteSource>(zip), why));
    CHECK_EQ(z.entries().size(), static_cast<std::size_t>(2));
    CHECK_EQ(z.entries()[0].lower_name, std::string("libs/tables/item/item.xml"));
    std::string text, err;
    CHECK(z.read_text(z.entries()[0], text, err));
    CHECK_EQ(text, std::string("hello"));
    CHECK(z.read_text(z.entries()[1], text, err));
    CHECK_EQ(text, kPlain + kPlain + kPlain);
    CHECK(z.find("LIBS/tables/ITEM/item__dlc.xml") == &z.entries()[1]);
    CHECK(z.find("missing.xml") == nullptr);
}

TEST(zip_rejects_garbage_and_truncated_archives) {
    ZipArchive z;
    std::string why;
    CHECK(!z.open(std::make_unique<MemoryByteSource>(bytes_of("not a zip at all, just text")), why));
    CHECK(!why.empty());
    auto zip = build_zip({{"a.xml", bytes_of("x"), 0}});
    zip.resize(zip.size() - 10);  // cut the end-of-central-directory record
    CHECK(!z.open(std::make_unique<MemoryByteSource>(zip), why));
    CHECK(!z.open(std::make_unique<MemoryByteSource>(std::vector<std::uint8_t>{}), why));
}

TEST(zip_entry_errors_are_reported_not_crashed) {
    auto broken = kDeflated;
    broken.resize(20);  // truncated deflate stream
    auto zip = build_zip({{"enc.xml", bytes_of("x"), 0, 0, 1},                  // encrypted flag
                          {"lzma.xml", bytes_of("x"), 14},                      // unsupported method
                          {"bad.xml", broken, 8, 198},                          // corrupt stream
                          {"big.xml", bytes_of(std::string(100, 'a')), 0},      // over the size cap below
                          {"lie.xml", bytes_of("abc"), 0}});
    ZipArchive z;
    std::string why;
    CHECK(z.open(std::make_unique<MemoryByteSource>(zip), why));
    std::string text, err;
    CHECK(!z.read_text(z.entries()[0], text, err));
    CHECK(err.find("encrypted") != std::string::npos);
    CHECK(!z.read_text(z.entries()[1], text, err));
    CHECK(err.find("method") != std::string::npos);
    CHECK(!z.read_text(z.entries()[2], text, err));
    CHECK(err.find("corrupt") != std::string::npos);
    CHECK(!z.read_text(z.entries()[3], text, err, 50));
    CHECK(err.find("large") != std::string::npos);
}

TEST(zip_stored_entry_with_mismatched_sizes_is_rejected) {
    auto zip = build_zip({{"lie.xml", bytes_of("abc"), 0}});
    // central directory uncompressed size (offset 24 in the CD record) := 99
    const std::size_t cd = zip.size() - 22 - (46 + 7);
    zip[cd + 24] = 99;
    kt::pak::ZipArchive z;
    std::string why, text, err;
    CHECK(z.open(std::make_unique<kt::pak::MemoryByteSource>(zip), why));
    CHECK(!z.read_text(z.entries()[0], text, err));
    CHECK(err.find("size") != std::string::npos);
}

TEST(zip_central_directory_pointing_past_the_end_is_rejected) {
    auto zip = build_zip({{"a.xml", bytes_of("x"), 0}});
    // corrupt the EOCD's central-directory offset (last 6..2 bytes before the comment length)
    const std::size_t eocd = zip.size() - 22;
    zip[eocd + 16] = 0xFF;
    zip[eocd + 17] = 0xFF;
    zip[eocd + 18] = 0xFF;
    ZipArchive z;
    std::string why;
    CHECK(!z.open(std::make_unique<MemoryByteSource>(zip), why));
}
