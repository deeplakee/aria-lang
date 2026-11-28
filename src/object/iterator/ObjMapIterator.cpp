#include "object/iterator/ObjMapIterator.hpp"

#include "error/ErrorCode.hpp"
#include "memory/GC.hpp"
#include "object/ObjList.hpp"
#include "object/ObjMap.hpp"
#include "runtime/ObjMovement.hpp"
#include "value/AriaHashTable.hpp"
#include "value/Value.hpp"

namespace aria {

    ObjMapIterator::ObjMapIterator(ObjMap* map) : ObjIterator{}, map_{map}, position_{0} {
        ASSERT(map != nullptr, "map must not be null");
    }

    void ObjMapIterator::trace(GC& gc) const noexcept {
        gc.mark_object(map_); // 键值经 ObjMap::trace 级联
    }

    usize ObjMapIterator::size() const noexcept { return sizeof(ObjMapIterator); }

    bool ObjMapIterator::has_next() const noexcept { return map_->table().scan_from(position_).has_value(); }

    Opt<Value> ObjMapIterator::next(AriaExeContext& ctx) {
        const auto result = map_->table().scan_from(position_);
        if (!result) {
            return ctx.fail(ErrorCode::IterationExhausted, "iterator exhausted");
        }
        position_ = result->next_position;
        // GC 时序:迭代器于调用方槽 0 栈根、map 经其 trace 可达(键值随之);new_list 顶部 maybe_collect
        // 时 list 未诞生,push 两元素(trivial 不触 GC)后随返回值写回槽发布,窗口内无 GC 点。
        const auto list = new_list(ctx.gc());
        list->elements().push(result->entry.key);
        list->elements().push(result->entry.value);
        return Value::from_obj(list);
    }

    ObjMapIterator* new_map_iterator(GC& gc, ObjMap* map) { return gc.new_object<ObjMapIterator>(map); }

} // namespace aria
