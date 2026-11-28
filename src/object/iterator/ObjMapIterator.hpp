#ifndef ARIA_OBJ_MAP_ITERATOR_HPP
#define ARIA_OBJ_MAP_ITERATOR_HPP

#include "common.hpp"
#include "object/iterator/ObjIterator.hpp"

namespace aria {

    class ObjMap;

    // map 迭代器:每次从当前表扫描占用槽；next 每步产出一个 [k, v] 二元 list。
    class ObjMapIterator final : public ObjIterator {
    public:
        // map 恒非空(ctor ASSERT)。
        explicit ObjMapIterator(ObjMap* map);

        ~ObjMapIterator() override = default;

        void trace(GC& gc) const noexcept override;

        [[nodiscard]]
        usize size() const noexcept override;

        [[nodiscard]]
        bool has_next() const noexcept override;

        [[nodiscard]]
        Opt<Value> next(AriaExeContext& ctx) override;

    private:
        ObjMap* map_;
        usize   position_;
    };

    // 工厂:分配 ObjMapIterator(单次分配);调用方须已根化 map,建成即写回槽发布。
    [[nodiscard]]
    ObjMapIterator* new_map_iterator(GC& gc, ObjMap* map);

} // namespace aria

#endif // ARIA_OBJ_MAP_ITERATOR_HPP
