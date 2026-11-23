#include <gtest/gtest.h>

#include <atomic>
#include <cerrno>
#include <format>
#include <fstream>
#include <iterator>
#include <tuple>

#include "sys.hpp"

#ifdef SYS_WINDOWS
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <process.h>
    #include <windows.h>
#else
    #include <unistd.h>
#endif

#include "object/ObjModule.hpp"
#include "object/ObjString.hpp"
#include "runtime/AriaVM.hpp"
#include "util/fs.hpp"
#include "util/source_file.hpp"

using namespace aria;

namespace {

    constexpr Pair<StringView, u8> kFunctions[] = {
            {"read_file", 1},      {"write_file", 2},  {"append_file", 2}, {"exists", 1},
            {"is_file", 1},        {"is_dir", 1},      {"list_dir", 1},    {"create_dir", 1},
            {"create_dir_all", 1}, {"remove_file", 1}, {"remove_dir", 1},
    };

    String path_text(const stdfs::path& path) {
#ifdef SYS_WINDOWS
        const auto text = path.generic_u8string();
        return String{text.begin(), text.end()};
#else
        return path.native();
#endif
    }

    class StdlibFsTest : public testing::Test {
    protected:
        void SetUp() override {
            vm_.gc().set_stress(true);
#ifdef SYS_WINDOWS
            const auto process_id = _getpid();
#else
            const auto process_id = getpid();
#endif
            static std::atomic<u64> sequence{0};
            const auto              test_name = testing::UnitTest::GetInstance()->current_test_info()->name();
            for (;;) {
                const auto candidate = stdfs::path{testing::TempDir()} /
                                       std::format("aria_fs_{}_{}_{}", test_name, process_id, sequence.fetch_add(1));
                std::error_code error;
                if (stdfs::create_directory(candidate, error)) {
                    root_ = candidate;
                    break;
                }
                ASSERT_TRUE(!error || error == std::errc::file_exists) << error.message();
            }
            set_text("root", path_text(root_));
        }

        void TearDown() override {
            if (!root_.empty()) {
                std::error_code error;
                std::ignore = stdfs::remove_all(root_, error);
                EXPECT_FALSE(error) << error.message();
            }
        }

        void set_text(const StringView name, const StringView text) { inputs_[String{name}] = String{text}; }

        Result<Value, Error> run(const StringView body) {
            auto& gc = vm_.gc();
            // 合成模块目录故意不存在，文件操作仍须相对进程 cwd 而非模块目录。
            const auto module = new_module(gc, "<fs_test>", "/nonexistent/aria_fs_module");
            const auto guard  = gc.make_guard(module);
            for (const auto& [name, text]: inputs_) {
                const auto key       = new_string(gc, name);
                const auto key_guard = gc.make_guard(key);
                const auto value     = new_string(gc, text);
                module->globals().set(Value::from_obj(key), Value::from_obj(value));
            }
            SourceFile source{String{"<fs_test>"}, String{"<fs_test>"},
                              std::format("import \"std:fs\" as fs;\n{}", body)};
            return vm_.run(source, module);
        }

        testing::AssertionResult succeeds(const StringView body) {
            const auto result = run(body);
            if (!result) {
                return testing::AssertionFailure() << result.error().message();
            }
            return testing::AssertionSuccess();
        }

        void expect_error(const StringView body, const ErrorCode code, const StringView detail) {
            const auto result = run(body);
            ASSERT_FALSE(result.has_value());
            EXPECT_EQ(result.error().code(), code);
            EXPECT_NE(result.error().message().find(detail), StringView::npos) << result.error().message();
        }

        void write_native(const stdfs::path& path, const StringView data) {
            auto file = std::ofstream{path, std::ios::binary};
            ASSERT_TRUE(file.is_open());
            file.write(data.data(), static_cast<std::streamsize>(data.size()));
            file.close();
            ASSERT_FALSE(file.fail());
        }

        String read_native(const stdfs::path& path) {
            auto file = std::ifstream{path, std::ios::binary};
            return String{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
        }

        AriaVM      vm_;
        stdfs::path root_;

    private:
        HashMap<String, String> inputs_;
    };

} // namespace

TEST_F(StdlibFsTest, NativeWritesReturnOkOrFilesystemError) {
    EXPECT_EQ(fs::write_file(root_ / "missing" / "file", "data", std::ios::trunc), fs::FsErrCode::NotFound);
    EXPECT_FALSE(stdfs::exists(root_ / "missing"));

    const auto missing = fs::read_all(root_ / "missing");
    ASSERT_FALSE(missing.has_value());
    EXPECT_EQ(missing.error(), fs::FsErrCode::NotFound);

    const auto path = root_ / "file";
    EXPECT_EQ(fs::write_file(path, "data", std::ios::trunc), fs::FsErrCode::Ok);
    EXPECT_EQ(fs::write_file(path, "!", std::ios::app), fs::FsErrCode::Ok);
    EXPECT_EQ(read_native(path), "data!");
}

TEST_F(StdlibFsTest, WritesAndAppendsRawBytesAcrossBufferBoundaries) {
    auto payload = String{"\xEF\xBB\xBF"
                          "first\r\nsecond\nlast\r"};
    for (usize index = 0; index < 13000; ++index) {
        payload.push_back(static_cast<char>(index % 256));
    }
    set_text("payload", payload);
    ASSERT_TRUE(succeeds(R"(
        var path = root + "/data.bin";
        assert(fs.write_file(path, payload) === nil);
        assert(fs.read_file(path) === payload);
        assert(fs.append_file(path, payload) === nil);
        assert(fs.read_file(path) === payload + payload);
    )"));
    auto expected = payload;
    expected.append(payload);
    EXPECT_EQ(read_native(root_ / "data.bin"), expected);
}

TEST_F(StdlibFsTest, ReadsNativeBytesAndHandlesExactBufferLengths) {
    const auto payload = String(8192, static_cast<char>(0xFF));
    write_native(root_ / "native.bin", payload);
    set_text("payload", payload);
    ASSERT_TRUE(succeeds(R"(
        assert(fs.read_file(root + "/native.bin") === payload);
    )"));
}

TEST_F(StdlibFsTest, EmptyWritesCreateTruncateAndLeaveNoExtraNewline) {
    ASSERT_TRUE(succeeds(R"(
        var path = root + "/empty.bin";
        assert(fs.append_file(path, "") === nil);
        assert(fs.exists(path));
        assert(fs.read_file(path) === "");
        fs.write_file(path, "long content");
        fs.write_file(path, "x");
        fs.append_file(path, "y");
        assert(fs.read_file(path) === "xy");
        fs.write_file(path, "");
        assert(fs.read_file(path) === "");
        fs.write_file(root + "/new.bin", "");
        assert(fs.is_file(root + "/new.bin"));
    )"));
    EXPECT_EQ(stdfs::file_size(root_ / "empty.bin"), 0u);
    EXPECT_EQ(stdfs::file_size(root_ / "new.bin"), 0u);
}

TEST_F(StdlibFsTest, QueriesDistinguishFilesDirectoriesAndMissingTargets) {
    write_native(root_ / "file", "data");
    ASSERT_TRUE(succeeds(R"(
        assert(fs.exists(root));
        assert(fs.is_dir(root));
        assert(!fs.is_file(root));
        assert(fs.exists(root + "/file"));
        assert(fs.is_file(root + "/file"));
        assert(!fs.is_dir(root + "/file"));
        assert(!fs.exists(root + "/missing"));
        assert(!fs.is_file(root + "/missing"));
        assert(!fs.is_dir(root + "/missing"));
        assert(fs.is_dir("."));
    )"));
    for (const auto name: {"exists", "is_file", "is_dir"}) {
        expect_error(std::format("fs.{}(root + \"/file/child\");", name), ErrorCode::IoError, "not a directory");
    }
}

TEST_F(StdlibFsTest, RelativePathsUseProcessWorkingDirectory) {
    std::error_code error;
    const auto      relative = stdfs::relative(root_, stdfs::current_path(), error);
    if (error || relative.empty()) {
        GTEST_SKIP() << "temporary directory has no relative path from the working directory";
    }
    set_text("relative_root", path_text(relative));
    ASSERT_TRUE(succeeds(R"(
        var path = relative_root + "/relative.bin";
        fs.write_file(path, "relative");
        fs.append_file(path, "!");
        assert(fs.read_file(path) == "relative!");
        assert(fs.is_file(path));
        assert(fs.list_dir(relative_root) == ["relative.bin"]);
    )"));
    EXPECT_EQ(read_native(root_ / "relative.bin"), "relative!");
}

TEST_F(StdlibFsTest, CreatesOneLevelOrAllParentsAndReportsChanges) {
    ASSERT_TRUE(succeeds(R"(
        assert(fs.create_dir(root + "/one") === true);
        assert(fs.create_dir(root + "/one") === false);
        assert(fs.create_dir_all(root + "/one") === false);
        assert(fs.create_dir_all(root + "/a/b/c") === true);
        assert(fs.is_dir(root + "/a/b/c"));
        assert(fs.create_dir_all(root + "/a/b/c") === false);
        assert(fs.create_dir_all(root) === false);
    )"));
    expect_error("fs.create_dir(root + \"/missing/child\");", ErrorCode::IoError, "no such file or directory");
    EXPECT_FALSE(stdfs::exists(root_ / "missing"));
    write_native(root_ / "file", "data");
    expect_error("fs.create_dir(root + \"/file\");", ErrorCode::IoError, "cannot create directory");
    expect_error("fs.create_dir_all(root + \"/file/child\");", ErrorCode::IoError, "cannot create directory");
}

TEST_F(StdlibFsTest, ListsSortedNamesIncludingHiddenEntriesWithoutRecursing) {
    write_native(root_ / "z.txt", "z");
    write_native(root_ / "A.txt", "a");
    write_native(root_ / ".hidden", "hidden");
    ASSERT_TRUE(stdfs::create_directory(root_ / "sub"));
    write_native(root_ / "sub" / "inside", "nested");
    ASSERT_TRUE(succeeds(R"(
        var names = fs.list_dir(root);
        assert(names == [".hidden", "A.txt", "sub", "z.txt"]);
        assert(fs.list_dir(root + "/sub") == ["inside"]);
        for (var index = 0; index < 200; ++index) { var garbage = [index, str(index)]; }
        assert(names == [".hidden", "A.txt", "sub", "z.txt"]);
        fs.create_dir(root + "/empty");
        assert(fs.list_dir(root + "/empty") == []);
    )"));
    expect_error("fs.list_dir(root + \"/missing\");", ErrorCode::IoError, "cannot list directory");
    expect_error("fs.list_dir(root + \"/A.txt\");", ErrorCode::IoError, "not a directory");
}

TEST_F(StdlibFsTest, RemovesOnlyRequestedKindsAndReturnsFalseForMissingEntries) {
    ASSERT_TRUE(succeeds(R"(
        var path = root + "/file";
        fs.write_file(path, "keep");
        fs.create_dir(root + "/dir");
        assert(fs.remove_file(path) === true);
        assert(fs.remove_file(path) === false);
        assert(fs.remove_dir(root + "/dir/") === true);
        assert(fs.remove_dir(root + "/dir") === false);
        assert(fs.remove_file(root + "/missing/child") === false);
        assert(fs.remove_dir(root + "/missing/child/") === false);
    )"));
    write_native(root_ / "file", "keep");
    ASSERT_TRUE(stdfs::create_directory(root_ / "dir"));
    expect_error("fs.remove_file(root + \"/dir\");", ErrorCode::IoError, "cannot remove file");
    expect_error("fs.remove_file(root + \"/dir/\");", ErrorCode::IoError, "is a directory");
    expect_error("fs.remove_dir(root + \"/file\");", ErrorCode::IoError, "not a directory");
    write_native(root_ / "dir" / "child", "keep");
    expect_error("fs.remove_dir(root + \"/dir\");", ErrorCode::IoError, "directory not empty");
    EXPECT_EQ(read_native(root_ / "file"), "keep");
    EXPECT_EQ(read_native(root_ / "dir" / "child"), "keep");
    for (const auto name: {"remove_file", "remove_dir"}) {
        expect_error(std::format("fs.{}(root + \"/file/child\");", name), ErrorCode::IoError, "not a directory");
    }
}

TEST_F(StdlibFsTest, RejectsDirectoryReadsAndMissingParentWrites) {
    expect_error("fs.read_file(root);", ErrorCode::IoError, "cannot read file");
    expect_error("fs.read_file(root + \"/missing\");", ErrorCode::IoError, "no such file or directory");
    expect_error("fs.write_file(root, \"data\");", ErrorCode::IoError, "cannot write file");
    expect_error("fs.append_file(root, \"data\");", ErrorCode::IoError, "cannot append to file");
    expect_error("fs.write_file(root + \"/missing/file\", \"data\");", ErrorCode::IoError, "no such file or directory");
    expect_error("fs.append_file(root + \"/missing/file\", \"data\");", ErrorCode::IoError,
                 "no such file or directory");
    EXPECT_FALSE(stdfs::exists(root_ / "missing"));
}

TEST_F(StdlibFsTest, ChecksEveryFunctionArityAndArgumentTypeBeforePaths) {
    for (const auto& [name, count]: kFunctions) {
        SCOPED_TRACE(name);
        expect_error(std::format("fs.{}();", name), ErrorCode::WrongArity, "function expects");
        expect_error(std::format("fs.{}(\"\", \"\", \"\");", name), ErrorCode::WrongArity, "function expects");
        const StringView arguments = count == 2 ? "12, \"data\"" : "12";
        expect_error(std::format("fs.{}({});", name, arguments), ErrorCode::TypeMismatch,
                     "argument must be a string, got Int");
    }
    expect_error("fs.write_file(\"\", 12);", ErrorCode::TypeMismatch, "argument must be a string, got Int");
    expect_error("fs.append_file(\"\", 12);", ErrorCode::TypeMismatch, "argument must be a string, got Int");
}

TEST_F(StdlibFsTest, RejectsEmptyAndNullPathsForEveryFunction) {
    set_text("bad_path", String{"bad\0path", 8});
    for (const auto& [name, count]: kFunctions) {
        SCOPED_TRACE(name);
        const StringView extra = count == 2 ? ", \"data\"" : "";
        expect_error(std::format("fs.{}(\"\"{});", name, extra), ErrorCode::IoError, "path must not be empty");
        expect_error(std::format("fs.{}(bad_path{});", name, extra), ErrorCode::IoError,
                     "bad\\x{00}path': path must not contain null bytes");
    }
}

TEST_F(StdlibFsTest, TypeFailuresDoNotCreateOrTruncateFiles) {
    write_native(root_ / "keep", "original");
    for (const auto name: {"write_file", "append_file"}) {
        expect_error(std::format("fs.{}(root + \"/keep\", [1]);", name), ErrorCode::TypeMismatch, "got List");
        expect_error(std::format("fs.{}(root + \"/new\", [1]);", name), ErrorCode::TypeMismatch, "got List");
    }
    EXPECT_EQ(read_native(root_ / "keep"), "original");
    EXPECT_FALSE(stdfs::exists(root_ / "new"));
    ASSERT_TRUE(succeeds(R"(
        var rendered = 0;
        def Data {
            __str__() { rendered += 1; return "coerced"; }
        }
        for (operation in [fs.write_file, fs.append_file]) {
            var caught = false;
            try { operation(root + "/keep", Data()); } catch (error) {
                assert(error.message().contains("TypeMismatch argument must be a string"));
                caught = true;
            }
            assert(caught);
        }
        assert(rendered == 0);
        assert(fs.read_file(root + "/keep") == "original");
    )"));
}

TEST_F(StdlibFsTest, ModuleCacheFirstClassFunctionsAndCaughtErrorsRemainUsable) {
    ASSERT_TRUE(succeeds(R"(
        import "std:fs" as again;
        assert(fs === again);
        assert(str(fs) == "<module std:fs>");
        var write = fs.write_file;
        var read = fs.read_file;
        fun exercise() {
            var local = 41;
            var caught = false;
            try { read(root + "/missing"); } catch (error) {
                assert(type(error) == "Exception");
                assert(error.message().contains("IoError cannot read file"));
                caught = true;
            }
            assert(caught);
            write(root + "/after", str(local + 1));
            assert(read(root + "/after") == "42");
            return local + 1;
        }
        assert(exercise() == 42);
    )"));
    EXPECT_EQ(read_native(root_ / "after"), "42");
    expect_error("fs.exists = 1;", ErrorCode::TypeMismatch, "type Module does not support field assignment");
    ASSERT_TRUE(succeeds("assert(fs.is_dir(root));"));
}

TEST_F(StdlibFsTest, FollowsLinksForIoAndQueriesButRemovesOnlyTheLinks) {
    write_native(root_ / "target", "original");
    ASSERT_TRUE(stdfs::create_directory(root_ / "target_dir"));
    std::error_code error;
    stdfs::create_symlink(root_ / "target", root_ / "file_link", error);
#ifdef SYS_WINDOWS
    if (error == std::errc::permission_denied || error == std::errc::operation_not_permitted ||
        error.value() == ERROR_PRIVILEGE_NOT_HELD) {
        GTEST_SKIP() << "creating symbolic links is not permitted: " << error.message();
    }
#endif
    ASSERT_FALSE(error) << error.message();
    stdfs::create_directory_symlink(root_ / "target_dir", root_ / "dir_link", error);
    ASSERT_FALSE(error) << error.message();
    stdfs::create_symlink(root_ / "missing", root_ / "broken", error);
    ASSERT_FALSE(error) << error.message();
    stdfs::create_directory_symlink(root_ / "missing_dir", root_ / "broken_dir", error);
    ASSERT_FALSE(error) << error.message();
    ASSERT_TRUE(succeeds(R"(
        assert(fs.exists(root + "/file_link"));
        assert(fs.is_file(root + "/file_link"));
        assert(!fs.is_dir(root + "/file_link"));
        assert(fs.is_dir(root + "/dir_link"));
        assert(!fs.is_file(root + "/dir_link"));
        assert(!fs.exists(root + "/broken"));
        assert(!fs.is_file(root + "/broken"));
        assert(!fs.is_dir(root + "/broken"));
        assert(!fs.exists(root + "/broken_dir"));
        assert(fs.list_dir(root).contains("broken"));
        assert(fs.read_file(root + "/file_link") == "original");
        fs.write_file(root + "/file_link", "changed");
        fs.append_file(root + "/file_link", "!");
        assert(fs.read_file(root + "/target") == "changed!");
        assert(fs.create_dir(root + "/dir_link") === false);
        assert(fs.create_dir_all(root + "/dir_link/child") === true);
    )"));
    expect_error("fs.remove_dir(root + \"/dir_link\");", ErrorCode::IoError, "not a directory");
    expect_error("fs.remove_dir(root + \"/dir_link/\");", ErrorCode::IoError, "not a directory");
    expect_error("fs.remove_dir(root + \"/broken\");", ErrorCode::IoError, "not a directory");
    expect_error("fs.remove_dir(root + \"/broken_dir\");", ErrorCode::IoError, "not a directory");
    ASSERT_TRUE(succeeds(R"(
        assert(fs.remove_file(root + "/file_link") === true);
        assert(fs.remove_file(root + "/dir_link") === true);
        assert(fs.remove_file(root + "/broken") === true);
        assert(fs.remove_file(root + "/broken") === false);
        assert(fs.remove_file(root + "/broken_dir") === true);
        assert(fs.remove_file(root + "/broken_dir") === false);
        assert(fs.read_file(root + "/target") == "changed!");
        assert(fs.is_dir(root + "/target_dir/child"));
    )"));
    EXPECT_TRUE(stdfs::is_directory(root_ / "target_dir" / "child"));
    EXPECT_EQ(read_native(root_ / "target"), "changed!");
}

TEST_F(StdlibFsTest, RejectsDirectoryLinkWithTrailingSeparatorsEvenWhenTargetIsEmpty) {
    ASSERT_TRUE(stdfs::create_directory(root_ / "empty"));
    std::error_code error;
    stdfs::create_directory_symlink(root_ / "empty", root_ / "link", error);
#ifdef SYS_WINDOWS
    if (error == std::errc::permission_denied || error == std::errc::operation_not_permitted ||
        error.value() == ERROR_PRIVILEGE_NOT_HELD) {
        GTEST_SKIP() << "creating symbolic links is not permitted: " << error.message();
    }
#endif
    ASSERT_FALSE(error) << error.message();
    expect_error("fs.remove_dir(root + \"/link///\");", ErrorCode::IoError, "not a directory");
    EXPECT_TRUE(stdfs::is_directory(root_ / "empty"));
    EXPECT_TRUE(stdfs::is_symlink(stdfs::symlink_status(root_ / "link")));
}

TEST_F(StdlibFsTest, SupportsUnicodePathsAndBytewiseNameOrder) {
    set_text("name", "\xE7\x9B\xAE\xE5\xBD\x95-\xF0\x9F\x8C\x8D");
    ASSERT_TRUE(succeeds(R"(
        var directory = root + "/" + name;
        assert(fs.create_dir(directory));
        fs.write_file(directory + "/" + name, "content");
        assert(fs.read_file(directory + "/" + name) == "content");
        assert(fs.list_dir(directory) == [name]);
        fs.write_file(directory + "/z", "");
        fs.write_file(directory + "/A", "");
        assert(fs.list_dir(directory) == ["A", "z", name]);
        assert(fs.remove_file(directory + "/" + name));
        assert(fs.remove_file(directory + "/z"));
        assert(fs.remove_file(directory + "/A"));
        assert(fs.remove_dir(directory));
    )"));
}

#ifndef SYS_WINDOWS
TEST_F(StdlibFsTest, PreservesNonUtf8UnixFileNames) {
    const auto name = String{"raw-\xFF"};
    errno           = 0;
    auto file       = std::ofstream{root_ / name, std::ios::binary};
    if (!file.is_open()) {
        const auto error = std::error_code{errno, std::generic_category()};
        GTEST_SKIP() << "native filesystem rejects a non-UTF8 name: " << error.message();
    }
    file.write("raw", 3);
    file.close();
    ASSERT_FALSE(file.fail());
    set_text("name", name);
    ASSERT_TRUE(succeeds(R"(
        assert(fs.list_dir(root) == [name]);
        assert(fs.read_file(root + "/" + name) == "raw");
        fs.write_file(root + "/" + name, "changed");
        assert(fs.remove_file(root + "/" + name));
    )"));
}

TEST_F(StdlibFsTest, PermissionFailuresAreNotReportedAsMissing) {
    const auto locked = root_ / "locked";
    ASSERT_TRUE(stdfs::create_directory(locked));
    write_native(locked / "file", "protected");
    stdfs::permissions(locked, stdfs::perms::none);
    std::error_code error;
    std::ignore = stdfs::status(locked / "file", error);
    if (error != std::errc::permission_denied) {
        stdfs::permissions(locked, stdfs::perms::owner_all);
        GTEST_SKIP() << "directory access is not restricted for this user";
    }
    // 先保存结果再恢复权限，避免断言提前退出后残留不可清理的目录。
    auto results = List<Result<Value, Error>>{};
    for (const auto& [name, count]: kFunctions) {
        const StringView extra = count == 2 ? ", \"data\"" : "";
        results.push_back(run(std::format("fs.{}(root + \"/locked/file\"{});", name, extra)));
    }
    stdfs::permissions(locked, stdfs::perms::owner_all);
    for (const auto& result: results) {
        ASSERT_FALSE(result.has_value());
        EXPECT_EQ(result.error().code(), ErrorCode::IoError);
        EXPECT_NE(result.error().message().find("permission denied"), StringView::npos);
    }
    EXPECT_EQ(read_native(locked / "file"), "protected");
}
#else
TEST_F(StdlibFsTest, RejectsInvalidUtf8WindowsPathsForEveryFunction) {
    set_text("bad_path", String{"invalid-\xFF"});
    for (const auto& [name, count]: kFunctions) {
        const StringView extra = count == 2 ? ", \"data\"" : "";
        expect_error(std::format("fs.{}(bad_path{});", name, extra), ErrorCode::IoError, "invalid utf-8 path");
    }
}
#endif

#ifdef SYS_LINUX
TEST_F(StdlibFsTest, ReadsProcFilesWhoseReportedSizeIsZero) {
    std::error_code error;
    if (!stdfs::exists("/proc/version", error)) {
        GTEST_SKIP() << "/proc/version is unavailable";
    }
    ASSERT_EQ(stdfs::file_size("/proc/version"), 0u);
    ASSERT_TRUE(succeeds(R"(
        var text = fs.read_file("/proc/version");
        assert(text.starts_with("Linux version "));
        assert(text.size() > 0);
    )"));
}

TEST_F(StdlibFsTest, ReportsBufferedWriteFailures) {
    if (!stdfs::exists("/dev/full")) {
        GTEST_SKIP() << "/dev/full is unavailable";
    }
    expect_error("fs.write_file(\"/dev/full\", \"buffered\");", ErrorCode::IoError, "no space left on device");
    expect_error("fs.append_file(\"/dev/full\", \"buffered\");", ErrorCode::IoError, "no space left on device");
}
#endif
