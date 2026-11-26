#ifndef ARIA_FS_HPP
#define ARIA_FS_HPP

#include <filesystem>
#include <ios>

#include "type.hpp"

namespace aria {
    // std::filesystem 的统一简写,全库仅此一处定义,消费方勿再各自重复。
    namespace stdfs = std::filesystem;
} // namespace aria

namespace aria::fs {
    // 文件系统错误码,按百位分段:0xx 通用 / 1xx 路径 / 2xx 权限 / 3xx I/O / 4xx 符号链接 / 5xx 操作语义。
    enum class FsErrCode : i32 {
        Ok      = 0,
        Unknown = 1,

        InvalidPath             = 100,
        PathTooLong             = 101,
        NotFound                = 102,
        AlreadyExists           = 103,
        EmptyPath               = 104,
        NullByteInPath          = 105,
        InvalidPathEncoding     = 106,
        InvalidFileNameEncoding = 107,

        PermissionDenied      = 200,
        ReadOnlyFs            = 201,
        OperationNotPermitted = 202,

        IoError          = 300,
        DiskFull         = 301,
        TooManyOpenFiles = 302,
        IsDirectory      = 303, // 期望文件但遇到了目录
        NotADirectory    = 304, // 期望目录但遇到了文件
        FileInUse        = 305,

        SymlinkLoop   = 400,
        BrokenSymlink = 401,

        NotEmpty        = 500, // 删除非空目录
        CrossDeviceLink = 501, // 跨设备移动/硬链接
        UnsupportedOp   = 502, // 当前文件系统不支持该操作
        InvalidEncoding = 503, // 文件内容不是合法的 UTF-8
    };

    // 稳定的英文错误原因，不依赖系统消息的语言。
    [[nodiscard]]
    inline StringView error_reason(const FsErrCode error) {
        switch (error) {
            case FsErrCode::Ok:
                return "success";
            case FsErrCode::InvalidPath:
                return "invalid argument";
            case FsErrCode::PathTooLong:
                return "file name too long";
            case FsErrCode::NotFound:
            case FsErrCode::BrokenSymlink:
                return "no such file or directory";
            case FsErrCode::AlreadyExists:
                return "file exists";
            case FsErrCode::EmptyPath:
                return "path must not be empty";
            case FsErrCode::NullByteInPath:
                return "path must not contain null bytes";
            case FsErrCode::InvalidPathEncoding:
                return "invalid utf-8 path";
            case FsErrCode::InvalidFileNameEncoding:
                return "invalid unicode file name";
            case FsErrCode::PermissionDenied:
                return "permission denied";
            case FsErrCode::ReadOnlyFs:
                return "read-only file system";
            case FsErrCode::OperationNotPermitted:
                return "operation not permitted";
            case FsErrCode::DiskFull:
                return "no space left on device";
            case FsErrCode::TooManyOpenFiles:
                return "too many open files";
            case FsErrCode::IsDirectory:
                return "is a directory";
            case FsErrCode::NotADirectory:
                return "not a directory";
            case FsErrCode::FileInUse:
                return "device or resource busy";
            case FsErrCode::SymlinkLoop:
                return "too many levels of symbolic links";
            case FsErrCode::NotEmpty:
                return "directory not empty";
            case FsErrCode::CrossDeviceLink:
                return "cross-device link";
            case FsErrCode::UnsupportedOp:
                return "operation not supported";
            case FsErrCode::InvalidEncoding:
                return "invalid utf-8 content";
            default:
                return "input/output error";
        }
    }

    // 路径转换

    // 不规范化路径；Windows 严格按 UTF-8 转换，Unix 保留原始字节。
    [[nodiscard]]
    Result<stdfs::path, FsErrCode> parse_path(StringView text);

    [[nodiscard]]
    Result<String, FsErrCode> current_dir();

    [[nodiscard]]
    Result<String, FsErrCode> program_dir();

    // 返回绝对路径（仅按当前工作目录补全，不解析符号链接与 "."/".."）
    [[nodiscard]]
    Result<String, FsErrCode> absolute(StringView path);

    // B 是相对 A 的相对路径，返回 B 的绝对路径：拼接后经 weakly_canonical 规范化（解析已存在部分
    // 的符号链接、消除 "."/".."）；尚不存在的尾部仅做词法规范化，目标不存在也成功返回。
    [[nodiscard]]
    Result<String, FsErrCode> resolve(StringView base, StringView rel);

    // 拆文件路径为入口模块身份 {name, dir}:name = stem(剥最后扩展名),dir = dirname(absolute(path));
    // absolute 失败退化为原路径(best effort),name 可能为空(目录/空/无文件名),据此判定加载错误;不读盘不校验存在性。
    [[nodiscard]]
    Pair<String, String> module_name_and_dir(StringView path);

    // 文件读写

    // 以 seekg(end)+tellg 探测大小后一次读入：对报告 st_size=0 的特殊文件（/proc、sysfs 等）
    // 会静默得到空串而非报错，本函数面向常规文件（源码加载）。
    [[nodiscard]]
    Result<String, FsErrCode> read_file(StringView path);

    // 二进制读取到 EOF，返回前关闭文件并检查关闭结果。
    [[nodiscard]]
    Result<String, FsErrCode> read_all(const stdfs::path& path);

    // 以指定模式写入全部字节；成功返回 Ok，刷新与关闭失败均返回错误码。
    [[nodiscard]]
    FsErrCode write_file(const stdfs::path& path, StringView content, std::ios::openmode mode);

    // 路径查询与目录操作

    // 跟随链接；仅目标不存在返回 not_found，中间组件不是目录仍报错。
    [[nodiscard]]
    Result<stdfs::file_status, FsErrCode> read_status(const stdfs::path& path);

    // 返回按无符号字节序排序的直接子项名称；路径不存在或不是目录时报错。
    [[nodiscard]]
    Result<List<String>, FsErrCode> list_dir(const stdfs::path& path);

    // 新建目录返回 true，已是目录返回 false；父目录必须存在。
    [[nodiscard]]
    Result<bool, FsErrCode> create_dir(const stdfs::path& path);

    // 创建缺失的目录层级；全部已存在返回 false。
    [[nodiscard]]
    Result<bool, FsErrCode> create_dir_all(const stdfs::path& path);

    // 删除文件或链接，拒绝真实目录；不存在返回 false。
    [[nodiscard]]
    Result<bool, FsErrCode> remove_file(const stdfs::path& path);

    // 只删除真实空目录，拒绝链接；不存在返回 false。
    [[nodiscard]]
    Result<bool, FsErrCode> remove_dir(const stdfs::path& path);
} // namespace aria::fs

#endif // ARIA_FS_HPP
