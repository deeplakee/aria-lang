// cli_dispatch 端到端测试：经 interpreter.hpp 的 CLI 分发核心驱动解释器，
// 覆盖 --help / --version / --eval / <file> / REPL 各路径与退出码。REPL 行读取器注入流式 lambda，
// 验证跨行全局持久与逐行容错。错误路径会向 stderr 输出（正常，同 test_interpret）。
#include <gtest/gtest.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

#include "interpreter.hpp"
#include "sys.hpp"

#ifdef SYS_WINDOWS
    #include <fcntl.h>
    #include <io.h>
    #include <process.h>
#else
    #include <unistd.h>
#endif

using aria::cli_dispatch;
using aria::i32;
using aria::LineReader;
using aria::String;
using aria::StringView;

namespace {

    constexpr i32  kIoTestSetupFailure = 125;
    constexpr auto kIoTestProcessId    = "ARIA_TEST_INTERNAL_STDIO_PROCESS_ID";

    i32 set_io_test_process_id(const char* value) {
#ifdef SYS_WINDOWS
        return _putenv_s(kIoTestProcessId, value ? value : "");
#else
        return value ? setenv(kIoTestProcessId, value, 1) : unsetenv(kIoTestProcessId);
#endif
    }

    class CliStdIoDeathTest : public testing::Test {
    protected:
        void SetUp() override {
            // 重新执行的死亡测试子进程沿用父进程的临时文件前缀。
            if (const auto* inherited_process_id = std::getenv(kIoTestProcessId)) {
                process_id_ = inherited_process_id;
                ASSERT_FALSE(process_id_.empty());
                ASSERT_EQ(process_id_.find_first_not_of("0123456789"), String::npos);
                return;
            }
#ifdef SYS_WINDOWS
            const auto process_id = _getpid();
#else
            const auto process_id = getpid();
#endif
            process_id_         = std::format("{}", process_id);
            has_set_process_id_ = true;
            ASSERT_EQ(set_io_test_process_id(process_id_.c_str()), 0);
        }

        void TearDown() override {
            if (has_set_process_id_) {
                EXPECT_EQ(set_io_test_process_id(nullptr), 0);
            }
        }

        String io_test_path(const StringView filename) const {
            const auto name = std::format("aria_{}_{}", process_id_, filename);
            return (std::filesystem::path{testing::TempDir()} / name).string();
        }

    private:
        String process_id_;
        bool   has_set_process_id_ = false;
    };

    // 写临时 .aria 文件，返回路径。
    std::string write_tmp_aria(const std::string_view name, const std::string_view content) {
        const auto    path = (std::filesystem::path{testing::TempDir()} / name).string();
        std::ofstream f{path};
        f << content;
        return path;
    }

    // 空读行器：立即 EOF，用于非 REPL 路径（repl_reader 仅在进入 REPL 时被消费）。
    aria::LineReader eof_reader() {
        return [](String&) { return false; };
    }

    // 流式读行器：从给定 istringstream 逐行读（std::getline 失败即 EOF 结束）。
    aria::LineReader stream_reader(std::istringstream& in) {
        return [&in](String& out) { return static_cast<bool>(std::getline(in, out)); };
    }

    // 便捷：从初始参数列表构造 argc/argv 调用分发核心（parse 跳过 argv[0]）。
    // argv[0] 占位程序名，其后为真实参数；string 存储须存活到 cli_dispatch 返回。
    int run_dispatch(std::initializer_list<const char*> args, aria::LineReader reader) {
        std::vector<std::string> storage;
        storage.reserve(args.size() + 1);
        storage.emplace_back("aria"); // argv[0] 程序名（被 parse 跳过）
        for (const char* a: args) {
            storage.emplace_back(a);
        }
        std::vector<char*> argv;
        argv.reserve(storage.size());
        for (auto& s: storage) {
            argv.push_back(s.data());
        }
        return cli_dispatch(static_cast<i32>(argv.size()), argv.data(), std::move(reader));
    }

    void redirect_input(const String& path, const char* mode) {
#ifdef SYS_WINDOWS
        std::FILE* stream;
        if (freopen_s(&stream, path.c_str(), mode, stdin) != 0) {
#else
        if (std::freopen(path.c_str(), mode, stdin) == nullptr) {
#endif
            std::_Exit(kIoTestSetupFailure);
        }
    }

    void redirect_to_broken_pipe(const i32 descriptor) {
        i32 pipe_descriptors[2];
#ifdef SYS_WINDOWS
        if (_pipe(pipe_descriptors, 4096, _O_BINARY) != 0) {
            std::_Exit(kIoTestSetupFailure);
        }
        if (_close(pipe_descriptors[0]) != 0 || _dup2(pipe_descriptors[1], descriptor) != 0 ||
            _close(pipe_descriptors[1]) != 0) {
            std::_Exit(kIoTestSetupFailure);
        }
#else
        if (pipe(pipe_descriptors) != 0) {
            std::_Exit(kIoTestSetupFailure);
        }
        if (close(pipe_descriptors[0]) != 0 || dup2(pipe_descriptors[1], descriptor) < 0 ||
            close(pipe_descriptors[1]) != 0) {
            std::_Exit(kIoTestSetupFailure);
        }
#endif
    }

    [[noreturn]] void run_cli(const String& argument) {
#ifdef SYS_WINDOWS
        // _wspawnv 将参数拼成命令行，脚本路径须保留为一个参数。
        const auto     quoted_argument = std::format(L"\"{}\"", std::filesystem::path{argument}.wstring());
        const wchar_t* args[]          = {L"aria", quoted_argument.c_str(), nullptr};
        const auto     status          = _wspawnv(_P_WAIT, L"" ARIA_TEST_EXECUTABLE, args);
        std::_Exit(status == -1 ? kIoTestSetupFailure : static_cast<i32>(status));
#else
        execl(ARIA_TEST_EXECUTABLE, "aria", argument.c_str(), static_cast<const char*>(nullptr));
        std::_Exit(kIoTestSetupFailure);
#endif
    }

} // namespace

// --help/-h：短路、打印帮助、退出码 0。
TEST(CliDispatch, HelpReturnsZero) {
    EXPECT_EQ(run_dispatch({"--help"}, eof_reader()), 0);
    EXPECT_EQ(run_dispatch({"-h"}, eof_reader()), 0);
}

// --version：短路、打印版本、退出码 0。
TEST(CliDispatch, VersionReturnsZero) { EXPECT_EQ(run_dispatch({"--version"}, eof_reader()), 0); }

// --version 优先于 --eval：eval 给出运行期必错的表达式（-> 1），版本短路则返 0。
TEST(CliDispatch, VersionTakesPrecedenceOverEval) {
    EXPECT_EQ(run_dispatch({"--version", "--eval", "1 / 0;"}, eof_reader()), 0);
}

// 未知选项：CLI 解析失败、退出码 1。
TEST(CliDispatch, UnknownOptionReturnsOne) { EXPECT_EQ(run_dispatch({"--nope"}, eof_reader()), 1); }

// 缺失选项值：--eval 无值 -> 解析失败 -> 1。
TEST(CliDispatch, EvalWithoutValueReturnsOne) { EXPECT_EQ(run_dispatch({"--eval"}, eof_reader()), 1); }

// --eval 合法算术：编译执行成功 -> 0。
TEST(CliDispatch, EvalOk) { EXPECT_EQ(run_dispatch({"--eval", "assert(1 + 2 * 3 == 7);"}, eof_reader()), 0); }

// -e 短形式等价。
TEST(CliDispatch, EvalShortForm) { EXPECT_EQ(run_dispatch({"-e", "assert(7 * 6 == 42);"}, eof_reader()), 0); }

TEST(CliDispatch, WritesStandardStreamsInOrder) {
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    const auto status = run_dispatch({"-e", R"(
        import "std:io" as io;
        def Label { __str__() { return "label"; } }
        var report = io.stderr.println;
        assert(report(Label()) == nil);
        assert(io.stderr.print("diagnostic") == nil);
        assert(io.stderr.print() == nil);
        assert(io.stderr.println() == nil);
        assert(io.stderr.flush() == nil);
        assert(io.stdout.print("first ") == nil);
        assert(io.stdout.print() == nil);
        assert(println("second") == nil);
        assert(io.stdout.println(3) == nil);
        assert(io.stdout.println() == nil);
        assert(println() == nil);
        assert(io.stdout.flush() == nil);
    )"},
                                     eof_reader());
    const auto output = testing::internal::GetCapturedStdout();
    const auto errors = testing::internal::GetCapturedStderr();
    EXPECT_EQ(status, 0);
    EXPECT_EQ(output, "first second\n3\n\n\n");
    EXPECT_EQ(errors, "label\ndiagnostic\n");
}

TEST_F(CliStdIoDeathTest, ReadsStandardInput) {
    const auto    path = io_test_path("ReadsStandardInput.txt");
    std::ofstream input{path, std::ios::binary};
    input << "  first  \r\r\n\nheader\r\n" << String(9000, 'x') << "\r\nlast\r";
    input.close();
    ASSERT_TRUE(input);

    EXPECT_EXIT(
            {
                redirect_input(path, "r");
                const auto status = run_dispatch({"-e", R"(
                    import "std:io" as io;
                    var read = io.stdin.read_line;
                    assert(read() == "  first  \r");
                    assert(read() == "");
                    assert(read() == "header");
                    assert(read() == "x" * 9000);
                    assert(read() == "last\r");
                    assert(read() == nil);
                    assert(io.stdin.read_all() == "");
                )"},
                                                 eof_reader());
                if (status != 0) {
                    std::_Exit(status);
                }

                redirect_input(path, "r");
                std::_Exit(run_dispatch({"-e", R"(
                    import "std:io" as io;
                    assert(io.stdin.read_line() == "  first  \r");
                    assert(io.stdin.read_all() == "\nheader\r\n" + "x" * 9000 + "\r\nlast\r");
                    assert(io.stdin.read_line() == nil);
                )"},
                                        eof_reader()));
            },
            testing::ExitedWithCode(0), "");
    std::filesystem::remove(path);
}

TEST_F(CliStdIoDeathTest, ReportsIoFailuresAndExitFlushFailure) {
    const auto    input  = io_test_path("ReportsIoFailuresAndExitFlushFailure.txt");
    const auto    script = io_test_path("ReportsIoFailuresAndExitFlushFailure.aria");
    std::ofstream source{script};
    source << R"(
        import "std:io" as io;
        for (read in [io.stdin.read_line, io.stdin.read_all]) {
            var failed = false;
            try { read(); } catch (error) {
                assert(error.message() == "Runtime: IoError cannot read from 'stdin'");
                failed = true;
            }
            assert(failed);
        }
        var text = "x" * 2000000;
        for (write in [io.stdout.print, io.stdout.println, println]) {
            var failed = false;
            try { write(text); } catch (error) {
                assert(error.message() == "Runtime: IoError cannot write to 'stdout'");
                failed = true;
            }
            assert(failed);
        }
        assert(io.stdout.print("buffered") == nil);
        var flush_failed = false;
        try { io.stdout.flush(); } catch (error) {
            assert(error.message() == "Runtime: IoError cannot flush 'stdout'");
            flush_failed = true;
        }
        assert(flush_failed);
        assert(io.stdout.print("buffered at exit") == nil);
        io.stderr.println("script finished");
    )";
    source.close();
    ASSERT_TRUE(source);

    EXPECT_EXIT(
            {
                redirect_input(input, "wb");
                redirect_to_broken_pipe(1);
                run_cli(script);
            },
            testing::ExitedWithCode(1), "script finished");
    std::filesystem::remove(input);
    std::filesystem::remove(script);
}

TEST_F(CliStdIoDeathTest, ExitsWhenErrorOutputFails) {
    const auto    input = io_test_path("ExitsWhenErrorOutputFails.txt");
    std::ofstream source{input};
    source << "1 / 0;\nexit\n";
    source.close();
    ASSERT_TRUE(source);

    // 同一输入在 stderr 可用时会打印行内错误并正常退出。
    EXPECT_EXIT(
            {
                redirect_input(input, "r");
                run_cli("--repl");
            },
            testing::ExitedWithCode(0), "DivisionByZero");
    EXPECT_EXIT(
            {
                redirect_input(input, "r");
                redirect_to_broken_pipe(2);
                run_cli("--repl");
            },
            testing::ExitedWithCode(1), "^$");
    std::filesystem::remove(input);
}

#ifndef SYS_WINDOWS
TEST(CliDispatch, PreservesHostSigpipeDisposition) {
    struct sigaction action{};
    action.sa_handler = SIG_DFL;
    ASSERT_EQ(sigemptyset(&action.sa_mask), 0);
    struct sigaction previous{};
    ASSERT_EQ(sigaction(SIGPIPE, &action, &previous), 0);

    EXPECT_EQ(run_dispatch({"-e", R"(import "std:io" as io; assert(io.stdout.print() == nil);)"}, eof_reader()), 0);
    struct sigaction current{};
    EXPECT_EQ(sigaction(SIGPIPE, nullptr, &current), 0);
    EXPECT_EQ(current.sa_handler, SIG_DFL);
    EXPECT_EQ(sigaction(SIGPIPE, &previous, nullptr), 0);
}
#endif

// --eval 编译错误（语法）-> 1。
TEST(CliDispatch, EvalCompileError) { EXPECT_EQ(run_dispatch({"-e", "var = ;"}, eof_reader()), 1); }

// --eval 运行期错误（整除零）-> 1。
TEST(CliDispatch, EvalRuntimeError) { EXPECT_EQ(run_dispatch({"-e", "1 / 0;"}, eof_reader()), 1); }

// <file> 合法脚本文件 -> 0。
TEST(CliDispatch, FileOk) {
    const auto path = write_tmp_aria("ok.aria", "assert(7 * 6 == 42);");
    EXPECT_EQ(run_dispatch({path.c_str()}, eof_reader()), 0);
}

// <file> 文件不存在 -> 加载失败 -> 1。
TEST(CliDispatch, FileNotFound) {
    const auto path = (std::filesystem::path{testing::TempDir()} / "nonexistent.aria").string();
    EXPECT_EQ(run_dispatch({path.c_str()}, eof_reader()), 1);
}

// <file> 文件内编译错误 -> 1。
TEST(CliDispatch, FileCompileError) {
    const auto path = write_tmp_aria("bad.aria", "var = ;");
    EXPECT_EQ(run_dispatch({path.c_str()}, eof_reader()), 1);
}

// 无参数 -> 默认 REPL；空输入立即 EOF -> 退出码 0。
TEST(CliDispatch, NoArgsDefaultsToRepl) {
    std::istringstream in;
    EXPECT_EQ(run_dispatch({}, stream_reader(in)), 0);
}

// REPL 跨行全局持久：首行 var x = 42; 次行 println(x); -> 打印 42，整轮退出码 0。
// 验证复用单个 <repl> 模块使顶层 var 经 DEF_GLOBAL 跨行保留。
TEST(CliDispatch, ReplGlobalsPersistAcrossLines) {
    std::istringstream in("var x = 42;\nprintln(x);\n");
    EXPECT_EQ(run_dispatch({}, stream_reader(in)), 0);
}

// REPL 赋值后读取跨行：var s = "hi"; 下一行 println(s + "!"); -> 输出 hi!。
TEST(CliDispatch, ReplStringGlobalsPersist) {
    std::istringstream in("var s = \"hi\";\nprintln(s + \"!\");\n");
    EXPECT_EQ(run_dispatch({}, stream_reader(in)), 0);
}

// REPL 逐行容错：一行运行期错误（除零）后，后续行仍可正常执行，整轮退出码 0。
TEST(CliDispatch, ReplContinuesAfterError) {
    std::istringstream in("1 / 0;\nprintln(2 + 3);\n");
    EXPECT_EQ(run_dispatch({}, stream_reader(in)), 0);
}

// REPL 空行跳过：空行不触发编译执行，后续有效行正常。
TEST(CliDispatch, ReplSkipsEmptyLines) {
    std::istringstream in("\n\nprintln(1);\n\n");
    EXPECT_EQ(run_dispatch({}, stream_reader(in)), 0);
}

// --repl 显式进入 REPL（即使后有 file 位置参数也走 REPL，因 --repl 优先于 <file>）。
TEST(CliDispatch, ExplicitReplFlag) {
    std::istringstream in("println(1 + 1);\n");
    EXPECT_EQ(run_dispatch({"--repl"}, stream_reader(in)), 0);
}

// --eval 优先于 --repl：同时给 --eval 与 --repl 时走 eval 一次性求值。
TEST(CliDispatch, EvalTakesPrecedenceOverRepl) {
    EXPECT_EQ(run_dispatch({"--eval", "println(\"eval\");", "--repl"}, eof_reader()), 0);
}
