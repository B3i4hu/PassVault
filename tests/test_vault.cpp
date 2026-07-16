#include <gtest/gtest.h>

#include "../src/core/vault.h"
#include "../src/util/string_util.h"

#include <Windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>

using passvault::core::Vault;
using passvault::core::Entry;
using passvault::core::SecureString;
using passvault::util::utf8_to_wide;

namespace fs = std::filesystem;

namespace {
std::wstring temp_file() {
    static int n = 0;
    char buf[256];
    std::snprintf(buf, sizeof(buf), "passvault_test_%d_%d.kpv2",
                  static_cast<int>(GetCurrentProcessId()), ++n);
    auto p = fs::temp_directory_path() / buf;
    return utf8_to_wide(p.string());
}
}

TEST(Vault, CreateAndOpenEmpty) {
    auto path = temp_file();
    {
        auto v = Vault::create(path, SecureString("master-pass-1"));
        EXPECT_EQ(v.entries().size(), 0u);
        EXPECT_FALSE(v.dirty());
    }
    {
        auto v = Vault::open(path, SecureString("master-pass-1"));
        EXPECT_EQ(v.entries().size(), 0u);
    }
    {
        EXPECT_THROW(Vault::open(path, SecureString("wrong-pass")),
                     passvault::core::vault_error);
    }
    std::error_code ec;
    fs::remove(path, ec);
}

TEST(Vault, AddSaveReopen) {
    auto path = temp_file();
    {
        auto v = Vault::create(path, SecureString("master-pass-2"));
        Entry e;
        e.name = "GitHub";
        e.username = "octocat";
        e.password = SecureString("p@ssw0rd!");
        e.url = "https://github.com";
        e.notes = "personal account";
        e.tags = {"coding", "social"};
        v.add(e);
        ASSERT_EQ(v.entries().size(), 1u);
        v.save();
    }
    {
        auto v = Vault::open(path, SecureString("master-pass-2"));
        ASSERT_EQ(v.entries().size(), 1u);
        const auto& e = v.entries()[0];
        EXPECT_EQ(e.name, "GitHub");
        EXPECT_EQ(e.username, "octocat");
        EXPECT_EQ(e.password.str(), "p@ssw0rd!");
        EXPECT_EQ(e.url, "https://github.com");
        EXPECT_EQ(e.notes, "personal account");
        ASSERT_EQ(e.tags.size(), 2u);
        EXPECT_EQ(e.tags[0], "coding");
    }
    std::error_code ec;
    fs::remove(path, ec);
}

TEST(Vault, TamperDetection) {
    auto path = temp_file();
    {
        auto v = Vault::create(path, SecureString("master-pass-3"));
        Entry e;
        e.name = "Site";
        e.password = SecureString("secret");
        v.add(e);
        v.save();
    }
    // Flip one byte near the end (in the footer HMAC).
    {
        std::ifstream in(path, std::ios::binary | std::ios::ate);
        ASSERT_TRUE(in);
        auto sz = in.tellg();
        in.seekg(0);
        std::vector<char> buf(static_cast<size_t>(sz));
        in.read(buf.data(), sz);
        in.close();
        // Modify a byte in the middle of the file (encrypted block region).
        std::size_t mid = buf.size() / 2;
        buf[mid] = static_cast<char>(buf[mid] ^ 0x55);
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(buf.data(), static_cast<std::streamsize>(buf.size()));
    }
    EXPECT_THROW(Vault::open(path, SecureString("master-pass-3")),
                 passvault::core::vault_error);
    std::error_code ec;
    fs::remove(path, ec);
}

TEST(Vault, UpdateAndRemove) {
    auto path = temp_file();
    auto v = Vault::create(path, SecureString("master-pass-4"));
    Entry e;
    e.name = "Original";
    e.password = SecureString("orig");
    std::string id = v.add(e);
    e.id = id;
    e.name = "Updated";
    e.password = SecureString("new");
    EXPECT_TRUE(v.update(e));
    const auto& found = v.entries()[0];
    EXPECT_EQ(found.name, "Updated");
    EXPECT_EQ(found.password.str(), "new");
    EXPECT_TRUE(v.remove(id));
    EXPECT_EQ(v.entries().size(), 0u);
    EXPECT_FALSE(v.remove("nonexistent"));
    std::error_code ec;
    fs::remove(path, ec);
}
