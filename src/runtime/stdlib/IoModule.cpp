#include "runtime/stdlib/IoModule.hpp"

#include <cstdio>

#include "object/ObjModule.hpp"
#include "object/ObjStream.hpp"
#include "object/ObjString.hpp"
#include "runtime/AriaVM.hpp"

namespace aria::stdlib {

    void register_io_exports(AriaVM& host, ObjModule* module) {
        auto& gc      = host.gc();
        auto  guard   = gc.make_guard();
        auto& globals = module->globals();

        const auto standard_input = gc.new_object<ObjStream>(stdin, ObjStream::Access::ReadOnly);
        guard.push(standard_input);
        const auto standard_output = gc.new_object<ObjStream>(stdout, ObjStream::Access::WriteOnly);
        guard.push(standard_output);
        const auto standard_error = gc.new_object<ObjStream>(stderr, ObjStream::Access::WriteOnly);
        guard.push(standard_error);

        globals.set(Value::from_obj(new_string(gc, "stdin")), Value::from_obj(standard_input));
        globals.set(Value::from_obj(new_string(gc, "stdout")), Value::from_obj(standard_output));
        globals.set(Value::from_obj(new_string(gc, "stderr")), Value::from_obj(standard_error));
    }

} // namespace aria::stdlib
