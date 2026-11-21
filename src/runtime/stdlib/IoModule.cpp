#include "runtime/stdlib/IoModule.hpp"

#include <cstdio>

#include "object/ObjClass.hpp"
#include "object/ObjModule.hpp"
#include "object/ObjStream.hpp"
#include "object/ObjString.hpp"
#include "runtime/AriaVM.hpp"
#include "runtime/Eval.hpp"
#include "runtime/builtins/Builtin.hpp"
#include "util/io.hpp"

namespace aria::stdlib {

    namespace {

        String describe_stream(const ObjStream* stream) {
            const auto handle = stream->stream();
            if (handle == stdin) {
                return "stdin";
            }
            if (handle == stdout) {
                return "stdout";
            }
            if (handle == stderr) {
                return "stderr";
            }
            return stream->repr();
        }

        bool fn_read_line(const NativeCallInfo& info) {
            auto& ctx = info.ctx();
            if (const auto count = info.size(); count != 0) {
                return ctx.arity_error(count, 0);
            }
            const auto self = info.receiver<ObjStream>();
            if (self == nullptr) {
                return false;
            }
            const auto result = io::read_line(self->stream());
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
            const auto self = info.receiver<ObjStream>();
            if (self == nullptr) {
                return false;
            }
            const auto text = io::read_all(self->stream());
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
            const auto self = info.receiver<ObjStream>();
            if (self == nullptr) {
                return false;
            }
            if (count == 1) {
                const auto rendered = Eval::stringify(ctx, info[0]);
                if (!rendered) {
                    return false;
                }
                const auto stream = self->stream();
                if (!io::write_text(stream, rendered->view())) {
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
            const auto self = info.receiver<ObjStream>();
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
            if (!io::write_line(self->stream(), text)) {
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
            const auto self = info.receiver<ObjStream>();
            if (self == nullptr) {
                return false;
            }
            auto* stream = self->stream();
            if (!io::flush(stream)) {
                return ctx.fail(ErrorCode::IoError, "cannot flush '{}'", describe_stream(self));
            }
            info.set_return_val(Value::nil_val());
            return true;
        }

        ObjClass* make_input_stream_class(GC& gc, ObjClass* super) {
            static constexpr BuiltinFnEntry kInputMethods[] = {
                    {"read_line", fn_read_line},
                    {"read_all", fn_read_all},
            };
            const auto klass = new_class(gc, "InputStream", super);
            const auto guard = gc.make_guard(klass);
            Builtin::register_class_methods(gc, klass, kInputMethods);
            return klass;
        }

        ObjClass* make_output_stream_class(GC& gc, ObjClass* super) {
            static constexpr BuiltinFnEntry kOutputMethods[] = {
                    {"print", fn_print},
                    {"println", fn_println},
                    {"flush", fn_flush},
            };
            const auto klass = new_class(gc, "OutputStream", super);
            const auto guard = gc.make_guard(klass);
            Builtin::register_class_methods(gc, klass, kOutputMethods);
            return klass;
        }

    } // namespace

    void register_io_exports(AriaVM& host, ObjModule* module) {
        auto& gc      = host.gc();
        auto  guard   = gc.make_guard();
        auto& globals = module->globals();

        const auto input_class = make_input_stream_class(gc, host.object_class());
        guard.push(input_class);
        const auto output_class = make_output_stream_class(gc, host.object_class());
        guard.push(output_class);

        const auto standard_input = gc.new_object<ObjStream>(input_class, stdin);
        guard.push(standard_input);
        const auto standard_output = gc.new_object<ObjStream>(output_class, stdout);
        guard.push(standard_output);
        const auto standard_error = gc.new_object<ObjStream>(output_class, stderr);
        guard.push(standard_error);

        globals.set(Value::from_obj(new_string(gc, "stdin")), Value::from_obj(standard_input));
        globals.set(Value::from_obj(new_string(gc, "stdout")), Value::from_obj(standard_output));
        globals.set(Value::from_obj(new_string(gc, "stderr")), Value::from_obj(standard_error));
    }

} // namespace aria::stdlib
