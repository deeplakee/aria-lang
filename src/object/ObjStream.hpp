#ifndef ARIA_OBJ_STREAM_HPP
#define ARIA_OBJ_STREAM_HPP

#include <cstdio>
#include <system_error>

#include "object/Object.hpp"

namespace aria {

    class ObjStream final : public Object {
    public:
        enum class Access : u8 { ReadOnly, WriteOnly, ReadWrite };

        [[nodiscard]]
        static constexpr StringView to_string(const Access access) noexcept {
            switch (access) {
                case Access::ReadOnly:
                    return "read_only";
                case Access::WriteOnly:
                    return "write_only";
                case Access::ReadWrite:
                    return "read_write";
            }
            UNREACHABLE();
        }

        // 借用非空 stream，须活过本对象。构造时句柄须已就绪，可按 access 开始操作。
        // ReadWrite 须使用已定位的二进制更新流，借用期间的 I/O 由本对象独占。
        ObjStream(std::FILE* stream, Access access);

        [[nodiscard]]
        Access access() const noexcept {
            return access_;
        }

        [[nodiscard]]
        bool can_read() const noexcept {
            return access_ == Access::ReadOnly || access_ == Access::ReadWrite;
        }

        [[nodiscard]]
        bool can_write() const noexcept {
            return access_ == Access::WriteOnly || access_ == Access::ReadWrite;
        }

        [[nodiscard]]
        bool refers_to(const std::FILE* stream) const noexcept {
            return stream_ == stream;
        }

        [[nodiscard]]
        Result<Opt<String>, std::errc> read_line();

        [[nodiscard]]
        Result<String, std::errc> read_all();

        [[nodiscard]]
        bool write_text(StringView text);

        [[nodiscard]]
        bool write_line(StringView text);

        [[nodiscard]]
        bool flush();

        void trace(GC& gc) const noexcept override {}

        [[nodiscard]]
        usize size() const noexcept override {
            return sizeof(ObjStream);
        }

        [[nodiscard]]
        Opt<Value> load_field_from_class(AriaExeContext& ctx, ObjString* name) override;

    private:
        enum class Direction : u8 { None, Read, Write };

        [[nodiscard]]
        bool prepare_read();

        [[nodiscard]]
        bool prepare_write();

        std::FILE* stream_;
        Access     access_;
        Direction  direction_ = Direction::None;
    };

} // namespace aria

#endif // ARIA_OBJ_STREAM_HPP
