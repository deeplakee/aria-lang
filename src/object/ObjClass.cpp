#include "object/ObjClass.hpp"

#include <format>

#include "memory/GC.hpp"
#include "object/ObjString.hpp"
#include "runtime/ObjMovement.hpp"
#include "value/Value.hpp"

namespace aria {

    ObjClass::ObjClass(GC& gc, ObjString* name, ObjClass* super) :
        Object{ObjType::CLASS}, name_{name}, superclass_{super}, field_{&gc} {
        ASSERT(name != nullptr, "class name must not be null");
    }

    void ObjClass::set_field(ObjString* name, const Value value) {
        field_.set(Value::from_obj(name), value); // 继承名/新名新建键、本类已有原槽更新、父表不动
    }

    void ObjClass::trace(GC& gc) const noexcept {
        gc.mark_object(name_);
        gc.mark_object(superclass_); // Object 根为 nullptr,mark_object 容 nullptr
        field_.trace(gc);            // 遍历占用槽 mark_value(key+value);方法闭包的 defining_class 经其 trace 级联
    }

    String ObjClass::repr() const {
        // name_ 恒非空(ctor ASSERT)。
        return std::format("<class {}>", name_->view());
    }

    Opt<Value> ObjClass::load_field_from_class(AriaExeContext& ctx, ObjString* name) {
        if (const auto v = ctx.class_class()->find_field(name)) { // 自元类链起,自身模板表出局
            return v;
        }
        return ctx.fail(ErrorCode::UndefinedProperty, "{} has no member '{}'", this->repr(), name->view());
    }

    Opt<Value> ObjClass::load_field(AriaExeContext& ctx, ObjString* name) {
        // 普通成员只读模板链;类对象自身的协议另由元类查询口提供。
        if (const auto value = find_field(name)) {
            return value;
        }
        return ctx.fail(ErrorCode::UndefinedProperty, "{} has no member '{}'", repr(), name->view());
    }

    Opt<Value> ObjClass::load_field_bound(AriaExeContext& ctx, ObjString* name) { return load_field(ctx, name); }

    bool ObjClass::store_field(AriaExeContext& ctx, ObjString* name, const Value value) {
        set_field(name, value);
        return true;
    }

    Opt<Value> ObjClass::find_field(ObjString* name) noexcept {
        for (auto klass = this; klass != nullptr; klass = klass->superclass_) {
            if (const auto entry = klass->field_.find(Value::from_obj(name))) {
                return entry->value; // 读穿透:链上首个命中值(拷出;写另经 set_field 落接收类)
            }
        }
        return std::nullopt;
    }

    ObjClass* new_class(GC& gc, ObjString* name, ObjClass* super) { return gc.new_object<ObjClass>(gc, name, super); }

    ObjClass* new_class(GC& gc, const StringView name, ObjClass* super) {
        // name_str 由本函数内部 intern 并自守跨下方 new_object;super 根化约定同显式名重载。
        const auto name_str = new_string(gc, name);
        const auto guard    = gc.make_guard(name_str);
        return new_class(gc, name_str, super);
    }

} // namespace aria
