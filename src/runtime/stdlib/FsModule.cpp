#include "runtime/stdlib/FsModule.hpp"

#include <ios>

#include "object/ObjList.hpp"
#include "object/ObjModule.hpp"
#include "object/ObjString.hpp"
#include "runtime/AriaVM.hpp"
#include "runtime/builtins/Builtin.hpp"
#include "util/fs.hpp"
#include "util/util.hpp"
#include "value/ObjBridge.hpp"

namespace aria::stdlib {

    namespace {

        bool io_error(AriaExeContext& ctx, const StringView operation, const StringView path,
                      const fs::FsErrCode error) {
            return ctx.fail(ErrorCode::IoError, "cannot {} '{}': {}", operation, util::escape_string(path),
                            fs::error_reason(error));
        }

        // 参数检查

        bool check_string_arguments(const NativeCallInfo& info, const u8 expected_count) {
            auto& ctx = info.ctx();
            if (const auto count = info.size(); count != expected_count) {
                return ctx.arity_error(count, expected_count);
            }
            for (usize index = 0; index < expected_count; ++index) {
                if (try_as_obj<ObjString>(info[index]) == nullptr) {
                    return ctx.fail(ErrorCode::TypeMismatch, "argument must be a string, got {}",
                                    type_name(info[index]));
                }
            }
            return true;
        }

        // 文件读写

        bool fn_read_file(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (!check_string_arguments(info, 1)) {
                return false;
            }
            const auto text = info[0].as_obj()->as<ObjString>()->view();
            const auto path = fs::parse_path(text);
            if (!path) {
                return io_error(ctx, "read file", text, path.error());
            }

            const auto content = fs::read_all(*path);
            if (!content) {
                return io_error(ctx, "read file", text, content.error());
            }
            info.set_return_val(Value::from_obj(new_string(ctx.gc(), *content)));
            return true;
        }

        bool fn_write_file(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (!check_string_arguments(info, 2)) {
                return false;
            }
            const auto text = info[0].as_obj()->as<ObjString>()->view();
            const auto path = fs::parse_path(text);
            if (!path) {
                return io_error(ctx, "write file", text, path.error());
            }
            const auto content = info[1].as_obj()->as<ObjString>()->view();
            if (const auto error = fs::write_file(*path, content, std::ios::trunc); error != fs::FsErrCode::Ok) {
                return io_error(ctx, "write file", text, error);
            }
            info.set_return_val(Value::nil_val());
            return true;
        }

        bool fn_append_file(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (!check_string_arguments(info, 2)) {
                return false;
            }
            const auto text = info[0].as_obj()->as<ObjString>()->view();
            const auto path = fs::parse_path(text);
            if (!path) {
                return io_error(ctx, "append to file", text, path.error());
            }
            const auto content = info[1].as_obj()->as<ObjString>()->view();
            if (const auto error = fs::write_file(*path, content, std::ios::app); error != fs::FsErrCode::Ok) {
                return io_error(ctx, "append to file", text, error);
            }
            info.set_return_val(Value::nil_val());
            return true;
        }

        // 路径查询

        bool fn_exists(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (!check_string_arguments(info, 1)) {
                return false;
            }
            const auto text = info[0].as_obj()->as<ObjString>()->view();
            const auto path = fs::parse_path(text);
            if (!path) {
                return io_error(ctx, "inspect path", text, path.error());
            }
            const auto status = fs::read_status(*path);
            if (!status) {
                return io_error(ctx, "inspect path", text, status.error());
            }
            info.set_return_val(Value::from_bool(stdfs::exists(*status)));
            return true;
        }

        bool fn_is_file(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (!check_string_arguments(info, 1)) {
                return false;
            }
            const auto text = info[0].as_obj()->as<ObjString>()->view();
            const auto path = fs::parse_path(text);
            if (!path) {
                return io_error(ctx, "inspect path", text, path.error());
            }
            const auto status = fs::read_status(*path);
            if (!status) {
                return io_error(ctx, "inspect path", text, status.error());
            }
            info.set_return_val(Value::from_bool(stdfs::is_regular_file(*status)));
            return true;
        }

        bool fn_is_dir(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (!check_string_arguments(info, 1)) {
                return false;
            }
            const auto text = info[0].as_obj()->as<ObjString>()->view();
            const auto path = fs::parse_path(text);
            if (!path) {
                return io_error(ctx, "inspect path", text, path.error());
            }
            const auto status = fs::read_status(*path);
            if (!status) {
                return io_error(ctx, "inspect path", text, status.error());
            }
            info.set_return_val(Value::from_bool(stdfs::is_directory(*status)));
            return true;
        }

        // 目录列举

        bool fn_list_dir(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (!check_string_arguments(info, 1)) {
                return false;
            }
            const auto text = info[0].as_obj()->as<ObjString>()->view();
            const auto path = fs::parse_path(text);
            if (!path) {
                return io_error(ctx, "list directory", text, path.error());
            }
            const auto names = fs::list_dir(*path);
            if (!names) {
                return io_error(ctx, "list directory", text, names.error());
            }
            const auto result = new_list(ctx.gc());
            const auto guard  = ctx.gc().make_guard(result);
            for (const auto& name: *names) {
                result->elements().push(Value::from_obj(new_string(ctx.gc(), name)));
            }
            info.set_return_val(Value::from_obj(result));
            return true;
        }

        // 目录创建

        bool fn_create_dir(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (!check_string_arguments(info, 1)) {
                return false;
            }
            const auto text = info[0].as_obj()->as<ObjString>()->view();
            const auto path = fs::parse_path(text);
            if (!path) {
                return io_error(ctx, "create directory", text, path.error());
            }
            const auto result = fs::create_dir(*path);
            if (!result) {
                return io_error(ctx, "create directory", text, result.error());
            }
            info.set_return_val(Value::from_bool(*result));
            return true;
        }

        bool fn_create_dir_all(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (!check_string_arguments(info, 1)) {
                return false;
            }
            const auto text = info[0].as_obj()->as<ObjString>()->view();
            const auto path = fs::parse_path(text);
            if (!path) {
                return io_error(ctx, "create directory", text, path.error());
            }
            const auto result = fs::create_dir_all(*path);
            if (!result) {
                return io_error(ctx, "create directory", text, result.error());
            }
            info.set_return_val(Value::from_bool(*result));
            return true;
        }

        // 文件与目录删除

        bool fn_remove_file(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (!check_string_arguments(info, 1)) {
                return false;
            }
            const auto text = info[0].as_obj()->as<ObjString>()->view();
            const auto path = fs::parse_path(text);
            if (!path) {
                return io_error(ctx, "remove file", text, path.error());
            }
            const auto result = fs::remove_file(*path);
            if (!result) {
                return io_error(ctx, "remove file", text, result.error());
            }
            info.set_return_val(Value::from_bool(*result));
            return true;
        }

        bool fn_remove_dir(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (!check_string_arguments(info, 1)) {
                return false;
            }
            const auto text = info[0].as_obj()->as<ObjString>()->view();
            const auto path = fs::parse_path(text);
            if (!path) {
                return io_error(ctx, "remove directory", text, path.error());
            }
            const auto result = fs::remove_dir(*path);
            if (!result) {
                return io_error(ctx, "remove directory", text, result.error());
            }
            info.set_return_val(Value::from_bool(*result));
            return true;
        }

        // 模块成员

        constexpr BuiltinFnEntry kFsFunctions[] = {
                // 文件读写
                {"read_file", fn_read_file},
                {"write_file", fn_write_file},
                {"append_file", fn_append_file},
                // 路径查询
                {"exists", fn_exists},
                {"is_file", fn_is_file},
                {"is_dir", fn_is_dir},
                // 目录列举
                {"list_dir", fn_list_dir},
                // 目录创建
                {"create_dir", fn_create_dir},
                {"create_dir_all", fn_create_dir_all},
                // 文件与目录删除
                {"remove_file", fn_remove_file},
                {"remove_dir", fn_remove_dir},
        };

    } // namespace

    void register_fs_exports(AriaVM& host, ObjModule* module) {
        Builtin::register_functions(host.gc(), module->globals(), kFsFunctions);
    }

} // namespace aria::stdlib
