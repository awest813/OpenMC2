#include "doctest/doctest.h"

#include "gameos.hpp"
#include "mclib.h"
#include "file.h"
#include "packet.h"

#include "test_utils.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace fs = std::filesystem;

// all paths are relative to the scratch directory test_main.cpp switches into

TEST_CASE("File: write then read back")
{
    const std::vector<unsigned char> data = test_utils::random_bytes(5000, 7);

    {
        File f;
        REQUIRE(f.create("file_roundtrip.bin") == NO_ERR);
        CHECK(f.write((MemoryPtr)data.data(), data.size()) == (long)data.size());
        f.close();
    }

    File f;
    REQUIRE(f.open("file_roundtrip.bin") == NO_ERR);
    CHECK(f.fileSize() == data.size());
    std::vector<unsigned char> read_back(data.size());
    CHECK(f.read(read_back.data(), (long)read_back.size()) == (long)read_back.size());
    CHECK(read_back == data);
    f.close();
}

TEST_CASE("File: Windows style paths from data files are converted and lowercased")
{
    // data files reference assets as e.g. "Data\Missions\Mc2_01.fit"
    fs::create_directories("winpath_dir/sub");
    {
        std::ofstream out("winpath_dir/sub/asset.txt", std::ios::binary);
        out << "hello";
    }

    File f;
    REQUIRE(f.open("WinPath_Dir\\SUB\\Asset.TXT") == NO_ERR);
    char buffer[6] = {};
    CHECK(f.read((MemoryPtr)buffer, 5) == 5);
    CHECK(std::string(buffer) == "hello");
    f.close();
}

#ifndef _WIN32
namespace {

void write_text(const char* path, const char* text)
{
    std::ofstream out(path, std::ios::binary);
    out << text;
}

std::string read_all(File& f)
{
    std::string s(f.fileSize(), '\0');
    f.read((MemoryPtr)&s[0], (long)s.size());
    return s;
}

} // namespace

TEST_CASE("resolvePathCase: finds mixed case files and directories")
{
    fs::create_directories("CaseDir/MixedSub");
    write_text("CaseDir/MixedSub/Data.FIT", "x");

    char out[256];
    CHECK(resolvePathCase("casedir/mixedsub/data.fit", out, sizeof(out)));
    CHECK(std::string(out) == "CaseDir/MixedSub/Data.FIT");

    CHECK(resolvePathCase("CASEDIR//MIXEDSUB/DATA.fit", out, sizeof(out)));
    CHECK(std::string(out) == "CaseDir//MixedSub/Data.FIT");

    // absolute paths
    const std::string abs = fs::absolute("casedir/mixedsub/data.fit").string();
    const std::string expected = fs::absolute("CaseDir/MixedSub/Data.FIT").string();
    CHECK(resolvePathCase(abs.c_str(), out, sizeof(out)));
    CHECK(std::string(out) == expected);

    // a missing file: the directories are resolved, the rest is left as written
    CHECK_FALSE(resolvePathCase("casedir/MIXEDSUB/New.fit", out, sizeof(out)));
    CHECK(std::string(out) == "CaseDir/MixedSub/New.fit");
    CHECK_FALSE(resolvePathCase("nosuchdir/MixedSub", out, sizeof(out)));
    CHECK(std::string(out) == "nosuchdir/MixedSub");

    // the output buffer is too small
    char tiny[4];
    CHECK_FALSE(resolvePathCase("casedir/mixedsub/data.fit", tiny, sizeof(tiny)));
}

TEST_CASE("resolvePathCase: picks the same match whatever the directory order")
{
    fs::create_directories("dupcase");
    write_text("dupcase/b.txt", "lower");
    write_text("dupcase/B.txt", "upper");

    char out[256];
    CHECK(resolvePathCase("DUPCASE/b.TXT", out, sizeof(out)));
    CHECK(std::string(out) == "dupcase/B.txt"); // 'B' < 'b'
}

TEST_CASE("resolvePathCase: sees files which are created, renamed and deleted")
{
    fs::create_directories("Changing");
    char out[256];
    for (int i = 0; i < 20; ++i) {
        const std::string name = "Changing/File" + std::to_string(i), lower = "changing/file" + std::to_string(i);
        CHECK_FALSE(resolvePathCase(lower.c_str(), out, sizeof(out)));
        write_text(name.c_str(), "x");
        CHECK(resolvePathCase(lower.c_str(), out, sizeof(out)));
        CHECK(std::string(out) == name);
        fs::rename(name, "Changing/Other");
        CHECK_FALSE(resolvePathCase(lower.c_str(), out, sizeof(out)));
        CHECK(resolvePathCase("changing/OTHER", out, sizeof(out)));
        fs::remove("Changing/Other");
        CHECK_FALSE(resolvePathCase("changing/OTHER", out, sizeof(out)));
    }
    // an old directory, which is not read again until it changes
    fs::last_write_time("Changing", fs::file_time_type::clock::now() - std::chrono::hours(1));
    CHECK_FALSE(resolvePathCase("changing/late", out, sizeof(out)));
    CHECK_FALSE(resolvePathCase("changing/late", out, sizeof(out)));
    write_text("Changing/Late", "x");
    CHECK(resolvePathCase("changing/late", out, sizeof(out)));
}

TEST_CASE("File: opens files whose case differs from the name asked for")
{
    // e.g. save games named by the player, or a home directory with capitals
    fs::create_directories("UserHome/SaveGame");
    write_text("UserHome/SaveGame/My Save.fit", "saved");

    File f;
    REQUIRE(f.open("UserHome/SaveGame/My Save.fit") == NO_ERR);
    CHECK(read_all(f) == "saved");
    f.close();

    File g;
    REQUIRE(g.open("userhome\\savegame\\MY SAVE.FIT") == NO_ERR);
    CHECK(read_all(g) == "saved");
    g.close();

    File missing;
    CHECK(missing.open("UserHome/SaveGame/none.fit") != NO_ERR);
}

TEST_CASE("File: create keeps the case of existing directories and files")
{
    fs::create_directories("CreateHome/Cfg");

    {
        // a new file goes into the existing directory, named in lowercase as before
        File f;
        REQUIRE(f.create("CreateHome/Cfg/Options.CFG") == NO_ERR);
        f.write((MemoryPtr)"one", 3);
        f.close();
    }
    CHECK(fs::exists("CreateHome/Cfg/options.cfg"));
    CHECK_FALSE(fs::exists("createhome"));

    {
        // an existing file is overwritten rather than shadowed by a lowercase copy
        write_text("CreateHome/Cfg/Keep.cfg", "old");
        File f;
        REQUIRE(f.create("createhome/cfg/keep.cfg") == NO_ERR);
        f.write((MemoryPtr)"new", 3);
        f.close();
        CHECK_FALSE(fs::exists("CreateHome/Cfg/keep.cfg"));
        File r;
        REQUIRE(r.open("CreateHome/Cfg/Keep.cfg") == NO_ERR);
        CHECK(read_all(r) == "new");
        r.close();
    }
}
#endif

TEST_CASE("PacketFile: raw, zlib and empty packets round-trip")
{
    const std::vector<unsigned char> raw = test_utils::random_bytes(3000, 1);
    std::vector<unsigned char> compressible(40000);
    for (size_t i = 0; i < compressible.size(); ++i)
        compressible[i] = (unsigned char)(i % 17);

    {
        PacketFile pak;
        REQUIRE(pak.create("test.pak") == NO_ERR);
        pak.reserve(3);
        // writePacket returns the number of bytes stored
        CHECK(pak.writePacket(0, (MemoryPtr)raw.data(), (unsigned int)raw.size(), STORAGE_TYPE_RAW) == (int)raw.size());
        CHECK(pak.writePacket(1, (MemoryPtr)compressible.data(), (unsigned int)compressible.size(), STORAGE_TYPE_ZLIB) > 0);
        pak.writePacket(2, nullptr, 0, STORAGE_TYPE_NUL);
        pak.close();
    }

    // the zlib packet should actually be stored compressed
    CHECK(fs::file_size("test.pak") < raw.size() + compressible.size() / 4);

    PacketFile pak;
    REQUIRE(pak.open("test.pak") == NO_ERR);
    REQUIRE(pak.getNumPackets() == 3);

    REQUIRE(pak.seekPacket(0) == NO_ERR);
    CHECK(pak.getStorageType() == STORAGE_TYPE_RAW);
    REQUIRE(pak.getPacketSize() == (int)raw.size());
    std::vector<unsigned char> buffer(raw.size());
    pak.readPacket(0, buffer.data());
    CHECK(buffer == raw);

    REQUIRE(pak.seekPacket(1) == NO_ERR);
    CHECK(pak.getStorageType() == STORAGE_TYPE_ZLIB);
    REQUIRE(pak.getPacketSize() == (int)compressible.size());
    buffer.assign(compressible.size(), 0);
    pak.readPacket(1, buffer.data());
    CHECK(buffer == compressible);

    // STORAGE_TYPE_NUL has the same value as ANY_PACKET_TYPE, so writePacket stores it as an empty RAW packet
    pak.seekPacket(2);
    CHECK(pak.getPacketSize() == 0);

    pak.close();
}

TEST_CASE("PacketFile: damaged files are rejected instead of read out of bounds")
{
    const std::vector<unsigned char> raw = test_utils::random_bytes(500, 3);
    {
        PacketFile pak;
        REQUIRE(pak.create("damaged_src.pak") == NO_ERR);
        pak.reserve(2);
        pak.writePacket(0, (MemoryPtr)raw.data(), (unsigned int)raw.size(), STORAGE_TYPE_RAW);
        pak.writePacket(1, (MemoryPtr)raw.data(), (unsigned int)raw.size(), STORAGE_TYPE_ZLIB);
        pak.close();
    }
    std::vector<char> bytes;
    {
        std::ifstream in("damaged_src.pak", std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    // file layout: version, offset of the first packet, then one offset per packet
    auto write_damaged = [&](size_t int_index, int32_t value) {
        std::vector<char> copy = bytes;
        memcpy(&copy[int_index * 4], &value, 4);
        std::ofstream out("damaged.pak", std::ios::binary);
        out.write(copy.data(), copy.size());
    };
    std::vector<unsigned char> buffer(raw.size());

    SUBCASE("undamaged, but packet numbers out of range") {
        write_damaged(0, (int32_t)PACKET_FILE_VERSION);
        PacketFile pak;
        REQUIRE(pak.open("damaged.pak") == NO_ERR);
        CHECK(pak.readPacket(0, buffer.data()) == (int)raw.size());
        CHECK(buffer == raw);
        CHECK(pak.readPacket(1, buffer.data()) == (int)raw.size());
        CHECK(buffer == raw);
        CHECK(pak.readPacketOffset(-2) == -1);
        CHECK(pak.readPacketOffset(2) == -1);
        pak.close();
    }
    SUBCASE("seek table larger than the file") {
        for (int32_t offset : { 0x7ffffff0, -16, 0 }) {
            CAPTURE(offset);
            write_damaged(1, offset);
            PacketFile pak;
            CHECK(pak.open("damaged.pak") != NO_ERR);
            CHECK(pak.getNumPackets() == 0);
            pak.close();
        }
    }
    SUBCASE("packet that ends before it starts") {
        write_damaged(2, 0x00ffffff); // first packet's offset is after the second packet's
        PacketFile pak;
        REQUIRE(pak.open("damaged.pak") == NO_ERR);
        CHECK(pak.readPacket(0, buffer.data()) == 0);
        pak.close();
    }
}
