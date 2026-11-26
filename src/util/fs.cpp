#include "util/fs.hpp"

#include <algorithm>
#include <cerrno>
#include <fstream>
#include <limits>
#include <system_error>
#include <utility>

#include "sys.hpp"

#if defined(SYS_WINDOWS)
    #include <windows.h>
#elif defined(SYS_LINUX)
    #include <climits>
    #include <unistd.h>
#elif defined(SYS_MACOS)
    #include <climits>
    #include <cstdlib>
    #include <mach-o/dyld.h>
#elif defined(SYS_FREEBSD)
    #include <climits>
    #include <sys/sysctl.h>
#endif

namespace aria::fs {

    namespace {

        constexpr usize kBufferSize = 4096;

        [[nodiscard]]
        FsErrCode to_fserr(const std::error_code& error) {
            if (!error) {
                return FsErrCode::Ok;
            }
            constexpr Pair<std::errc, FsErrCode> kCodes[] = {
                    {std::errc::no_such_file_or_directory, FsErrCode::NotFound},
                    {std::errc::not_a_directory, FsErrCode::NotADirectory},
                    {std::errc::is_a_directory, FsErrCode::IsDirectory},
                    {std::errc::permission_denied, FsErrCode::PermissionDenied},
                    {std::errc::operation_not_permitted, FsErrCode::OperationNotPermitted},
                    {std::errc::file_exists, FsErrCode::AlreadyExists},
                    {std::errc::directory_not_empty, FsErrCode::NotEmpty},
                    {std::errc::too_many_symbolic_link_levels, FsErrCode::SymlinkLoop},
                    {std::errc::no_space_on_device, FsErrCode::DiskFull},
                    {std::errc::read_only_file_system, FsErrCode::ReadOnlyFs},
                    {std::errc::filename_too_long, FsErrCode::PathTooLong},
                    {std::errc::too_many_files_open, FsErrCode::TooManyOpenFiles},
                    {std::errc::too_many_files_open_in_system, FsErrCode::TooManyOpenFiles},
                    {std::errc::device_or_resource_busy, FsErrCode::FileInUse},
                    {std::errc::invalid_argument, FsErrCode::InvalidPath},
                    {std::errc::operation_not_supported, FsErrCode::UnsupportedOp},
                    {std::errc::illegal_byte_sequence, FsErrCode::InvalidFileNameEncoding},
                    {std::errc::cross_device_link, FsErrCode::CrossDeviceLink},
            };
            for (const auto& [condition, code]: kCodes) {
                if (error == condition) {
                    return code;
                }
            }
            return FsErrCode::IoError;
        }

        [[nodiscard]]
        std::error_code last_file_error() {
            return errno != 0 ? std::error_code{errno, std::generic_category()}
                              : std::make_error_code(std::errc::io_error);
        }

        [[nodiscard]]
        Result<String, FsErrCode> entry_name(const stdfs::path& path) {
#ifdef SYS_WINDOWS
            if (path.native().size() > static_cast<usize>(std::numeric_limits<i32>::max())) {
                return std::unexpected(FsErrCode::PathTooLong);
            }
            try {
                const auto text = path.u8string();
                return String{text.begin(), text.end()};
            } catch (const std::system_error&) {
                return std::unexpected(FsErrCode::InvalidFileNameEncoding);
            }
#else
            return path.native();
#endif
        }

        [[nodiscard]]
        std::error_code missing_path_error(const stdfs::path& path, const std::error_code& error) {
            if (error != std::errc::no_such_file_or_directory) {
                return error;
            }
            // Windows 可能把中间组件为文件也报告为路径不存在，不能据此返回 false。
            auto parent = path.parent_path();
            while (!parent.empty()) {
                std::error_code parent_error;
                const auto      status = stdfs::status(parent, parent_error);
                if (!parent_error && stdfs::exists(status)) {
                    return stdfs::is_directory(status) ? error : std::make_error_code(std::errc::not_a_directory);
                }
                if (parent_error && parent_error != std::errc::no_such_file_or_directory) {
                    return parent_error;
                }
                auto next = parent.parent_path();
                if (next == parent) {
                    break;
                }
                parent = std::move(next);
            }
            return error;
        }

        [[nodiscard]]
        Result<String, FsErrCode> executable_path() {
#if defined(SYS_WINDOWS)
            // GetModuleFileNameW 不会告知所需缓冲区大小，需自行轮询扩容
            auto buf = std::wstring{MAX_PATH, L'\0'};
            for (;;) {
                const DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
                if (len == 0) {
                    return std::unexpected(FsErrCode::IoError);
                }
                if (len < buf.size()) {
                    return stdfs::path(buf.data(), buf.data() + len).string();
                }
                buf.resize(buf.size() * 2);
            }
#elif defined(SYS_LINUX)
            char          buf[4096];
            const ssize_t len = ::readlink("/proc/self/exe", buf, sizeof(buf));
            if (len < 0)
                return std::unexpected(to_fserr(last_file_error()));
            return String(buf, static_cast<usize>(len));
#elif defined(SYS_MACOS)
            char buf[PATH_MAX];
            u32  len = sizeof(buf);
            if (_NSGetExecutablePath(buf, &len) != 0)
                return std::unexpected(FsErrCode::PathTooLong);
            char real[PATH_MAX];
            if (!::realpath(buf, real))
                return std::unexpected(to_fserr(last_file_error()));
            return String{real};
#elif defined(SYS_FREEBSD)
            int   mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, -1};
            char  buf[PATH_MAX];
            usize len = sizeof(buf);
            if (::sysctl(mib, 4, buf, &len, nullptr, 0) < 0)
                return std::unexpected(to_fserr(last_file_error()));
            return String{buf};
#else
            return std::unexpected(FsErrCode::UnsupportedOp);
#endif
        }
    } // namespace


    // 路径转换

    Result<stdfs::path, FsErrCode> parse_path(const StringView text) {
        if (text.empty()) {
            return std::unexpected(FsErrCode::EmptyPath);
        }
        if (text.find('\0') != StringView::npos) {
            return std::unexpected(FsErrCode::NullByteInPath);
        }
#ifdef SYS_WINDOWS
        if (text.size() > static_cast<usize>(std::numeric_limits<i32>::max())) {
            return std::unexpected(FsErrCode::PathTooLong);
        }
        try {
            return stdfs::path{std::u8string{text.begin(), text.end()}};
        } catch (const std::system_error&) {
            return std::unexpected(FsErrCode::InvalidPathEncoding);
        }
#else
        return stdfs::path{String{text}};
#endif
    }

    Result<String, FsErrCode> current_dir() {
        std::error_code ec;
        const auto      p = stdfs::current_path(ec);
        if (ec) {
            return std::unexpected(to_fserr(ec));
        }
        return p.string();
    }

    Result<String, FsErrCode> program_dir() {
        auto exe = executable_path();
        if (!exe) {
            return std::unexpected(exe.error());
        }
        return stdfs::path{*exe}.parent_path().string();
    }

    Result<String, FsErrCode> absolute(const StringView path) {
        std::error_code ec;
        const auto      p = stdfs::absolute(stdfs::path{String{path}}, ec);
        if (ec) {
            return std::unexpected(to_fserr(ec));
        }
        return p.string();
    }

    Result<String, FsErrCode> resolve(const StringView base, const StringView rel) {
        std::error_code ec;
        const auto      p = stdfs::weakly_canonical(stdfs::path{String{base}} / String{rel}, ec);
        if (ec) {
            return std::unexpected(to_fserr(ec));
        }
        return p.string();
    }

    Pair<String, String> module_name_and_dir(const StringView path) {
        stdfs::path abs_p{String{path}};
        if (const auto abs = absolute(path)) {
            abs_p = stdfs::path{*abs};
        }
        String name = abs_p.filename().stem().string();
        String dir  = abs_p.parent_path().string();
        return {std::move(name), std::move(dir)};
    }

    // 文件读写

    Result<String, FsErrCode> read_file(const StringView path) {
        const auto file_path = String{path};
        // 打开目录不一定失败，必须在探测文件大小前拒绝目录；其他错误仍由打开操作报告。
        if (std::error_code error; stdfs::is_directory(file_path, error)) {
            return std::unexpected(FsErrCode::IsDirectory);
        }

        auto file = std::ifstream{file_path, std::ios::in | std::ios::binary};
        if (!file) {
            return std::unexpected(to_fserr(last_file_error()));
        }

        file.seekg(0, std::ios::end);
        const auto end_pos = file.tellg();
        if (!file || static_cast<std::streamoff>(end_pos) < 0) {
            return std::unexpected(FsErrCode::IoError);
        }

        file.seekg(0, std::ios::beg);

        const auto size   = static_cast<usize>(end_pos);
        auto       result = String(size, '\0'); // 例外：大括号会触发 initializer_list 窄化
        if (size > 0) {
            file.read(result.data(), static_cast<std::streamsize>(size));
            if (!file) // 实际读入字节数不足或发生 I/O 错误
            {
                return std::unexpected(FsErrCode::IoError);
            }
        }
        return result;
    }

    Result<String, FsErrCode> read_all(const stdfs::path& path) {
        std::error_code error;
        if (stdfs::is_directory(path, error)) {
            return std::unexpected(FsErrCode::IsDirectory);
        }
        if (error) {
            return std::unexpected(to_fserr(error));
        }
        errno     = 0;
        auto file = std::ifstream{path, std::ios::binary};
        if (!file) {
            return std::unexpected(to_fserr(last_file_error()));
        }
        auto content = String{};
        char buffer[kBufferSize];
        for (;;) {
            errno = 0;
            file.read(buffer, kBufferSize);
            if (file.bad() || (file.fail() && !file.eof())) {
                error = last_file_error();
                break;
            }
            content.append(buffer, static_cast<usize>(file.gcount()));
            if (file.eof()) {
                break;
            }
        }
        // 正常 EOF 会置 failbit；关闭前清掉它，才能单独检查关闭结果。
        file.clear();
        errno = 0;
        file.close();
        if (!error && file.fail()) {
            error = last_file_error();
        }
        if (error) {
            return std::unexpected(to_fserr(error));
        }
        return content;
    }

    FsErrCode write_file(const stdfs::path& path, const StringView content, const std::ios::openmode mode) {
        errno     = 0;
        auto file = std::ofstream{path, std::ios::binary | mode};
        if (!file) {
            return to_fserr(last_file_error());
        }
        std::error_code error;
        for (usize offset = 0; offset < content.size();) {
            const auto count = std::min(kBufferSize, content.size() - offset);
            errno            = 0;
            file.write(content.data() + offset, static_cast<std::streamsize>(count));
            if (!file) {
                error = last_file_error();
                break;
            }
            offset += count;
        }
        if (!error) {
            errno = 0;
            file.flush();
            if (!file) {
                error = last_file_error();
            }
        }
        file.clear();
        errno = 0;
        file.close();
        if (!error && file.fail()) {
            error = last_file_error();
        }
        return to_fserr(error);
    }

    // 路径查询与目录操作

    Result<stdfs::file_status, FsErrCode> read_status(const stdfs::path& path) {
        std::error_code error;
        auto            status = stdfs::status(path, error);
        if (!error && status.type() == stdfs::file_type::not_found) {
            error = std::make_error_code(std::errc::no_such_file_or_directory);
        }
        error = missing_path_error(path, error);
        if (error == std::errc::no_such_file_or_directory) {
            return stdfs::file_status{stdfs::file_type::not_found};
        }
        if (error) {
            return std::unexpected(to_fserr(error));
        }
        return status;
    }

    Result<List<String>, FsErrCode> list_dir(const stdfs::path& path) {
        // directory_iterator 对非目录的报错码跨平台不一致（MSVC 报 invalid argument），先按路径状态分类。
        const auto status = read_status(path);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (status->type() == stdfs::file_type::not_found) {
            return std::unexpected(FsErrCode::NotFound);
        }
        if (!stdfs::is_directory(*status)) {
            return std::unexpected(FsErrCode::NotADirectory);
        }
        auto names = List<String>{};
        // 构造与 increment 失败时标准保证迭代器变为 end，循环以 end 终止，错误统一在循环后判定。
        std::error_code error;
        auto            iterator = stdfs::directory_iterator{path, error};
        const auto      end      = stdfs::directory_iterator{};
        while (iterator != end) {
            auto name = entry_name(iterator->path().filename());
            if (!name) {
                return std::unexpected(name.error());
            }
            names.push_back(std::move(*name));
            iterator.increment(error);
        }
        if (error) {
            return std::unexpected(to_fserr(error));
        }
        std::ranges::sort(names, [](const String& lhs, const String& rhs) { return StringView{lhs}.compare(rhs) < 0; });
        return names;
    }

    Result<bool, FsErrCode> create_dir(const stdfs::path& path) {
        std::error_code error;
        const auto      was_created = stdfs::create_directory(path, error);
        if (error) {
            return std::unexpected(to_fserr(error));
        }
        return was_created;
    }

    Result<bool, FsErrCode> create_dir_all(const stdfs::path& path) {
        std::error_code error;
        const auto      was_created = stdfs::create_directories(path, error);
        if (error) {
            return std::unexpected(to_fserr(error));
        }
        return was_created;
    }

    Result<bool, FsErrCode> remove_file(const stdfs::path& path) {
        std::error_code error;
        const auto      status = stdfs::symlink_status(path, error);
        if (error && error != std::errc::no_such_file_or_directory) {
            return std::unexpected(to_fserr(error));
        }
        if (stdfs::is_directory(status)) {
            return std::unexpected(FsErrCode::IsDirectory);
        }
        const auto was_removed = stdfs::remove(path, error);
        if (!was_removed && !error) {
            error = std::make_error_code(std::errc::no_such_file_or_directory);
        }
        error = missing_path_error(path, error);
        if (error && error != std::errc::no_such_file_or_directory) {
            return std::unexpected(to_fserr(error));
        }
        return was_removed;
    }

    Result<bool, FsErrCode> remove_dir(const stdfs::path& path) {
        auto directory = path;
        // 末尾分隔符会使路径查询跟随目录链接，检查时须先去掉它们。
        while (directory.filename().empty() && directory != directory.root_path()) {
            directory = directory.parent_path();
        }
        std::error_code error;
        const auto      status = stdfs::symlink_status(directory, error);
        if (error && error != std::errc::no_such_file_or_directory) {
            return std::unexpected(to_fserr(error));
        }
        if (stdfs::exists(status) && !stdfs::is_directory(status)) {
            return std::unexpected(FsErrCode::NotADirectory);
        }
        const auto was_removed = stdfs::remove(path, error);
        if (!was_removed && !error) {
            error = std::make_error_code(std::errc::no_such_file_or_directory);
        }
        error = missing_path_error(path, error);
        if (error && error != std::errc::no_such_file_or_directory) {
            return std::unexpected(to_fserr(error));
        }
        return was_removed;
    }

} // namespace aria::fs
