// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "core/vasio/io/impl/AsioLocalSocketGuard.hpp"
#include "core/vasio/io/MakeAsioIoContext.hpp"

#include "util/Uuid.hpp"

#include "gtest/gtest.h"

#include <filesystem>
#include <fstream>
#include <memory>

#include "asio.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif


namespace {

namespace fs = std::filesystem;

using VSilKit::FromLocalSocketPath;
using VSilKit::LocalSocketGuard;
using VSilKit::MakeLocalSocketPath;
using VSilKit::SweepStaleLocalSockets;
using VSilKit::ToLocalSocketPath;


// std::filesystem::exists follows the AF_UNIX reparse point on Windows and fails, so query the entry itself.
bool Exists(const std::string& path)
{
#if defined(_WIN32)
    return ::GetFileAttributesW(FromLocalSocketPath(path).c_str()) != INVALID_FILE_ATTRIBUTES;
#else
    std::error_code errorCode;
    return fs::symlink_status(path, errorCode).type() != fs::file_type::not_found;
#endif
}

// Binds a listening local-domain socket. The asio convenience constructor sets SO_REUSEADDR, which AF_UNIX on
// Windows rejects.
auto Listen(asio::io_context& ioContext, const std::string& path) -> asio::local::stream_protocol::acceptor
{
    asio::local::stream_protocol::endpoint endpoint{path};
    asio::local::stream_protocol::acceptor acceptor{ioContext};
    acceptor.open(endpoint.protocol());
    acceptor.bind(endpoint);
    acceptor.listen();
    return acceptor;
}


class Test_LocalSocketGuard : public testing::Test
{
protected:
    fs::path directory;

    void SetUp() override
    {
#if !defined(_WIN32)
        GTEST_SKIP() << "Local-domain socket files are only guarded and swept on Windows";
#endif
        // Socket paths are limited to about 108 characters, keep the directory name short.
        const auto uuid = to_string(SilKit::Util::Uuid::GenerateRandom()).substr(0, 8);
        directory = fs::temp_directory_path() / ("sk-" + uuid);
        ASSERT_TRUE(fs::create_directory(directory));
    }

    void TearDown() override
    {
        std::error_code errorCode;
        for (const auto& name : createdFiles)
        {
            fs::remove(directory / name, errorCode);
        }
        fs::remove(directory, errorCode);
    }

    auto PathOf(const std::string& name) -> std::string
    {
        createdFiles.push_back(name);
        return ToLocalSocketPath(directory / name);
    }

    //! Simulates a killed process: the socket file stays behind, but nobody listens and nobody guards it.
    auto MakeStaleSocketFile(const std::string& name) -> std::string
    {
        const auto path = PathOf(name);
        asio::io_context ioContext;
        auto acceptor = Listen(ioContext, path);
        acceptor.close();
        EXPECT_TRUE(Exists(path)) << "closing a socket is expected to leave the file behind";
        return path;
    }

    static bool CanConnect(const std::string& path)
    {
        asio::io_context ioContext;
        asio::local::stream_protocol::socket socket{ioContext};
        asio::error_code errorCode;
        socket.connect(asio::local::stream_protocol::endpoint{path}, errorCode);
        return !errorCode;
    }

private:
    std::vector<std::string> createdFiles;
};


TEST_F(Test_LocalSocketGuard, guard_prevents_deletion_but_not_connection)
{
    const auto path = PathOf("guarded.silkit");

    asio::io_context ioContext;
    auto acceptor = Listen(ioContext, path);

    auto guard = LocalSocketGuard::Acquire(path);
    ASSERT_TRUE(guard.has_value());

    EXPECT_TRUE(CanConnect(path));

    std::error_code errorCode;
    EXPECT_FALSE(fs::remove(path, errorCode));
    EXPECT_TRUE(Exists(path));
    EXPECT_TRUE(CanConnect(path));

    guard->Release();
    EXPECT_TRUE(fs::remove(path, errorCode)) << errorCode.message();
}

TEST_F(Test_LocalSocketGuard, acquire_fails_for_missing_file)
{
    EXPECT_FALSE(LocalSocketGuard::Acquire(PathOf("missing.silkit")).has_value());
}

TEST_F(Test_LocalSocketGuard, sweep_removes_only_stale_socket_files)
{
    const auto stale = MakeStaleSocketFile("stale.silkit");
    const auto staleOtherExtension = MakeStaleSocketFile("stale.socket");

    const auto regular = PathOf("regular.silkit");
    std::ofstream{regular} << "not a socket";

    const auto live = PathOf("live.silkit");
    auto ioContext = VSilKit::MakeAsioIoContext({});
    auto acceptor = ioContext->MakeLocalAcceptor(live);

    EXPECT_EQ(SweepStaleLocalSockets(directory), 1u);

    EXPECT_FALSE(Exists(stale));
    EXPECT_TRUE(Exists(staleOtherExtension));
    EXPECT_TRUE(Exists(regular));
    EXPECT_TRUE(Exists(live));
    EXPECT_TRUE(CanConnect(live));
}

TEST_F(Test_LocalSocketGuard, acceptor_removes_its_guarded_file_on_destruction)
{
    const auto path = PathOf("owned.silkit");

    auto ioContext = VSilKit::MakeAsioIoContext({});
    auto acceptor = ioContext->MakeLocalAcceptor(path);
    ASSERT_TRUE(Exists(path));

    acceptor.reset();
    EXPECT_FALSE(Exists(path));
}

TEST_F(Test_LocalSocketGuard, guard_works_with_non_ascii_path)
{
    // AF_UNIX on Windows reads socket paths as UTF-8. bind and the guard must agree on the file. The CJK character is
    // not representable in common ANSI code pages.
    const auto subdirectory = directory / fs::path{L"\u00e4\u4e2d"};
    const auto path = ToLocalSocketPath(subdirectory / "guarded.silkit");
    ASSERT_TRUE(fs::create_directory(subdirectory));

    {
        auto ioContext = VSilKit::MakeAsioIoContext({});
        auto acceptor = ioContext->MakeLocalAcceptor(path);
        ASSERT_TRUE(Exists(path));
        EXPECT_TRUE(CanConnect(path));

        EXPECT_EQ(SweepStaleLocalSockets(subdirectory), 0u) << "the guard did not attach to the bound socket file";
        EXPECT_TRUE(Exists(path));
    }

    EXPECT_FALSE(Exists(path));

    std::error_code errorCode;
    fs::remove(subdirectory, errorCode);
}

// Runs on all platforms, no files are created.
TEST(Test_LocalSocketPath, socket_path_is_rejected_if_too_long)
{
    // Default file name length: 10 characters of the participant name, 16 hex digits, '.silkit'.
    const std::string fileName = "SilKitRegi0123456789abcdef.silkit";

    const auto shortDirectory = fs::temp_directory_path().root_path() / "sk";
    EXPECT_TRUE(MakeLocalSocketPath(shortDirectory, fileName).has_value());

    const auto longDirectory = shortDirectory / std::string(120, 'x');
    EXPECT_FALSE(MakeLocalSocketPath(longDirectory, fileName).has_value());
}

TEST_F(Test_LocalSocketGuard, socket_path_of_non_ascii_directory_can_be_bound)
{
    // AF_UNIX on Windows reads socket paths as UTF-8. The CJK character is not representable in common ANSI code pages.
    const auto subdirectory = directory / fs::path{L"\u00e4\u4e2d"};
    ASSERT_TRUE(fs::create_directory(subdirectory));

    const auto path = MakeLocalSocketPath(subdirectory, "bound.silkit");
    ASSERT_TRUE(path.has_value());

    {
        asio::io_context ioContext;
        auto acceptor = Listen(ioContext, *path);
        EXPECT_TRUE(Exists(*path));
        EXPECT_TRUE(CanConnect(*path));
    }

    VSilKit::RemoveLocalSocketFile(*path);
    EXPECT_FALSE(Exists(*path));

    std::error_code errorCode;
    fs::remove(subdirectory, errorCode);
}

TEST_F(Test_LocalSocketGuard, sweep_of_missing_directory_is_harmless)
{
    EXPECT_EQ(SweepStaleLocalSockets(directory / "does-not-exist"), 0u);
}

} // namespace
