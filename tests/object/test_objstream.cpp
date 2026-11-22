#include <gtest/gtest.h>

#include <cstdio>
#include <filesystem>
#include <format>

#include "object/ObjClass.hpp"
#include "object/ObjModule.hpp"
#include "object/ObjStream.hpp"
#include "object/ObjString.hpp"
#include "runtime/AriaVM.hpp"
#include "sys.hpp"
#include "util/io.hpp"
#include "util/source_file.hpp"
#include "value/Value.hpp"

#ifdef SYS_WINDOWS
    #include <process.h>
#else
    #include <unistd.h>
#endif

using aria::AriaVM;
using aria::new_module;
using aria::new_string;
using aria::ObjStream;
using aria::SourceFile;
using aria::String;
using aria::Value;
namespace io = aria::io;

namespace {

    class ObjStreamTest : public testing::Test {
    protected:
        void SetUp() override {
#ifdef SYS_WINDOWS
            const auto process_id = _getpid();
#else
            const auto process_id = getpid();
#endif
            path_ = std::filesystem::path{testing::TempDir()} /
                    std::format("aria_{}_objstream_read_write.bin", process_id);
            file_ = std::fopen(path_.string().c_str(), "w+b");
            ASSERT_NE(file_, nullptr);
        }

        void TearDown() override {
            if (file_ != nullptr) {
                EXPECT_EQ(std::fclose(file_), 0);
            }
            std::filesystem::remove(path_);
        }

        std::FILE* file_ = nullptr;

    private:
        std::filesystem::path path_;
    };

} // namespace

TEST_F(ObjStreamTest, AlternatesReadingAndWritingWithSharedMethods) {
    ASSERT_TRUE(io::write_text(file_, "a\r\nbc\r\n"));
    ASSERT_EQ(std::fseek(file_, 0, SEEK_SET), 0);
    {
        AriaVM host;
        auto&  gc = host.gc();
        gc.set_stress(true);

        const auto module       = new_module(gc, "<script>", "");
        const auto module_guard = gc.make_guard(module);
        {
            const auto stream = gc.new_object<ObjStream>(file_, ObjStream::Access::ReadWrite);
            const auto guard  = gc.make_guard(stream);
            const auto name   = new_string(gc, "file");
            module->globals().set(Value::from_obj(name), Value::from_obj(stream));
        }
        const auto class_name = new_string(gc, "TestStream");
        module->globals().set(Value::from_obj(class_name), Value::from_obj(host.stream_class()));

        SourceFile source{String{"<script>"}, String{"<script>"}, String{R"(
            assert(type(file) == "Stream");
            assert(is_a(file, TestStream));
            assert(is_a(file, Object));
            assert(file.access() == "read_write");
            var read = file.read_line;
            var write = file.print;
            var flush = file.flush;
            file = nil;
            # 列表分配触发 GC，此时绑定方法负责保活流。
            assert([read][0]() == "a");
            assert(write("") == nil);
            assert(flush() == nil);
            assert(write("Z") == nil);
            assert(read() == "c");
            assert(read() == nil);

            import "std:io" as io;
            assert(is_a(io.stdin, TestStream));
            assert(is_a(io.stdout, TestStream));
            assert(is_a(io.stderr, TestStream));
        )"}};
        const auto result = host.run(source, module);
        ASSERT_TRUE(result.has_value()) << result.error().message();
    }

    ASSERT_EQ(std::fseek(file_, 0, SEEK_SET), 0);
    const auto contents = io::read_all(file_);
    ASSERT_TRUE(contents && *contents == "a\r\nZc\r\n");
}
