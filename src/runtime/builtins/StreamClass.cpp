#include "runtime/builtins/StreamClass.hpp"

#include <cstdio>

#include "object/ObjClass.hpp"
#include "object/ObjStream.hpp"
#include "object/ObjString.hpp"
#include "runtime/Eval.hpp"
#include "runtime/builtins/Builtin.hpp"

namespace aria {

    namespace {

        String describe_stream(const ObjStream* stream) {
            if (stream->refers_to(stdin)) {
                return "stdin";
            }
            if (stream->refers_to(stdout)) {
                return "stdout";
            }
            if (stream->refers_to(stderr)) {
                return "stderr";
            }
            return stream->repr();
        }

        ObjStream* readable_stream(const NativeCallInfo& info) {
            const auto stream = info.receiver<ObjStream>();
            if (stream == nullptr) {
                return nullptr;
            }
            if (!stream->can_read()) {
                return info.ctx().fail(ErrorCode::IoError, "stream is not readable");
            }
            return stream;
        }

        ObjStream* writable_stream(const NativeCallInfo& info) {
            const auto stream = info.receiver<ObjStream>();
            if (stream == nullptr) {
                return nullptr;
            }
            if (!stream->can_write()) {
                return info.ctx().fail(ErrorCode::IoError, "stream is not writable");
            }
            return stream;
        }

        bool fn_access(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (const auto count = info.size(); count != 0) {
                return ctx.arity_error(count, 0);
            }
            const auto self = info.receiver<ObjStream>();
            if (self == nullptr) {
                return false;
            }
            const auto access = new_string(ctx.gc(), ObjStream::to_string(self->access()));
            info.set_return_val(Value::from_obj(access));
            return true;
        }

        bool fn_read_line(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (const auto count = info.size(); count != 0) {
                return ctx.arity_error(count, 0);
            }
            const auto self = readable_stream(info);
            if (self == nullptr) {
                return false;
            }
            const auto result = self->read_line();
            if (!result) {
                return ctx.fail(ErrorCode::IoError, "cannot read from '{}'", describe_stream(self));
            }

            const auto& line = *result;
            info.set_return_val(line ? Value::from_obj(new_string(ctx.gc(), *line)) : Value::nil_val());
            return true;
        }

        bool fn_read_all(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (const auto count = info.size(); count != 0) {
                return ctx.arity_error(count, 0);
            }
            const auto self = readable_stream(info);
            if (self == nullptr) {
                return false;
            }
            const auto text = self->read_all();
            if (!text) {
                return ctx.fail(ErrorCode::IoError, "cannot read from '{}'", describe_stream(self));
            }

            info.set_return_val(Value::from_obj(new_string(ctx.gc(), *text)));
            return true;
        }

        bool fn_print(const NativeCallInfo& info) {
            auto&      ctx   = info.ctx();
            const auto count = info.size();
            if (count > 1) {
                return ctx.arity_error_range(count, 0, 1);
            }
            const auto self = writable_stream(info);
            if (self == nullptr) {
                return false;
            }
            if (count == 1) {
                const auto rendered = Eval::stringify(ctx, info[0]);
                if (!rendered) {
                    return false;
                }
                if (!self->write_text(rendered->view())) {
                    return ctx.fail(ErrorCode::IoError, "cannot write to '{}'", describe_stream(self));
                }
            }
            info.set_return_val(Value::nil_val());
            return true;
        }

        bool fn_println(const NativeCallInfo& info) {
            auto&      ctx   = info.ctx();
            const auto count = info.size();
            if (count > 1) {
                return ctx.arity_error_range(count, 0, 1);
            }
            const auto self = writable_stream(info);
            if (self == nullptr) {
                return false;
            }
            auto text = StringView{};
            if (count == 1) {
                const auto rendered = Eval::stringify(ctx, info[0]);
                if (!rendered) {
                    return false;
                }
                text = rendered->view();
            }
            if (!self->write_line(text)) {
                return ctx.fail(ErrorCode::IoError, "cannot write to '{}'", describe_stream(self));
            }
            info.set_return_val(Value::nil_val());
            return true;
        }

        bool fn_flush(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (const auto count = info.size(); count != 0) {
                return ctx.arity_error(count, 0);
            }
            const auto self = writable_stream(info);
            if (self == nullptr) {
                return false;
            }
            if (!self->flush()) {
                return ctx.fail(ErrorCode::IoError, "cannot flush '{}'", describe_stream(self));
            }
            info.set_return_val(Value::nil_val());
            return true;
        }

        constexpr BuiltinFnEntry kStreamBuiltins[] = {
                {"access", fn_access}, {"read_line", fn_read_line}, {"read_all", fn_read_all},
                {"print", fn_print},   {"println", fn_println},     {"flush", fn_flush},
        };

    } // namespace

    ObjClass* StreamClass::make_class(GC& gc, ObjClass* super) {
        const auto klass = new_class(gc, "Stream", super);
        Builtin::register_class_methods(gc, klass, kStreamBuiltins);
        return klass;
    }

} // namespace aria
