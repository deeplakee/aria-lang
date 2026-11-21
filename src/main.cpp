// aria 解释器进程入口：isocline 行读取器 + argc/argv 透传。
#include "interpreter.hpp"

#include <csignal>
#include <cstdio>
#include <system_error>
#include <tuple>

#include "aria.hpp"
#include "isocline.h"
#include "sys.hpp"
#include "util/io.hpp"

using namespace aria;

namespace {

    // isocline 行读取器：提供行编辑 / 历史。EOF 或 exit/quit 指令时返回 false 结束 REPL；
    // 行（含空行）原样写入 out。
    bool isocline_reader(String& out) {
        char* input = ic_readline(kProductName.data()); // 常量字面量后备保证 '\0' 结尾;isocline 自动在提示符后追加 '>'
        if (input == nullptr) {
            return false; // EOF（Ctrl+D / 管道结束）
        }
        out = input;
        free(input); // isocline 返回的缓冲区由调用方释放
        if (out == "exit" || out == "quit") {
            return false;
        }
        return true;
    }

} // namespace

int main(const int argc, char* argv[]) {
#ifndef SYS_WINDOWS
    if (std::signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        std::ignore = io::write_line(stderr, "aria: cannot ignore SIGPIPE");
        return 1;
    }
#endif
    ic_set_history(nullptr, 500);
    i32 status = 0;
    try {
        status = cli_dispatch(argc, argv, isocline_reader);
    } catch (const std::system_error&) {
        status = 1;
    }
    const bool is_stdout_ok = io::flush(stdout) && !std::ferror(stdout);
    const bool is_stderr_ok = io::flush(stderr) && !std::ferror(stderr);
    return is_stdout_ok && is_stderr_ok ? status : 1;
}
