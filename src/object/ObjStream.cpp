#include "object/ObjStream.hpp"

#include "object/ObjClass.hpp"
#include "object/ObjString.hpp"
#include "runtime/AriaExeContext.hpp"
#include "util/io.hpp"

namespace aria {

    ObjStream::ObjStream(std::FILE* stream, const Access access) :
        Object{ObjType::STREAM}, stream_{stream}, access_{access} {
        ASSERT(stream != nullptr, "stream must not be null");
    }

    Result<Opt<String>, std::errc> ObjStream::read_line() {
        if (!prepare_read()) {
            return std::unexpected(std::errc::io_error);
        }
        return io::read_line(stream_);
    }

    Result<String, std::errc> ObjStream::read_all() {
        if (!prepare_read()) {
            return std::unexpected(std::errc::io_error);
        }
        return io::read_all(stream_);
    }

    bool ObjStream::write_text(const StringView text) {
        if (text.empty()) {
            return can_write();
        }
        return prepare_write() && io::write_text(stream_, text);
    }

    bool ObjStream::write_line(const StringView text) { return prepare_write() && io::write_line(stream_, text); }

    bool ObjStream::flush() {
        if (!can_write()) {
            return false;
        }
        // 更新流最近一次操作为读时，不得直接 fflush。
        if (access_ == Access::ReadWrite && direction_ != Direction::Write) {
            return true;
        }
        return io::flush(stream_);
    }

    Opt<Value> ObjStream::load_field_from_class(AriaExeContext& ctx, ObjString* name) {
        const auto klass = ctx.stream_class();
        if (const auto value = klass->find_field(name)) {
            return value;
        }
        return ctx.fail(ErrorCode::UndefinedProperty, "{} has no member '{}'", klass->repr(), name->view());
    }

    bool ObjStream::prepare_read() {
        if (!can_read() || (direction_ == Direction::Write && !io::flush(stream_))) {
            return false;
        }
        direction_ = Direction::Read;
        return true;
    }

    bool ObjStream::prepare_write() {
        if (!can_write()) {
            return false;
        }
        if (direction_ == Direction::Read) {
            // 按 stdio 的逻辑位置重新定位，丢掉还未消费的预读数据。
            std::fpos_t position{};
            if (std::fgetpos(stream_, &position) != 0 || std::fsetpos(stream_, &position) != 0) {
                return false;
            }
        }
        direction_ = Direction::Write;
        return true;
    }

} // namespace aria
