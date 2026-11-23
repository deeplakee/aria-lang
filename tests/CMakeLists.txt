# 测试目标：链接 aria_core（提供被测 util 头文件）与 GTest
add_executable(aria_tests
        # util
        util/test_utf8.cpp
        util/test_source_file.cpp
        util/test_fs.cpp
        util/test_cli.cpp
        util/test_io.cpp
        util/test_util.cpp
        util/test_str.cpp
        # value
        value/test_value.cpp
        value/test_aria_containers.cpp
        # compile
        compile/test_lexer.cpp
        compile/test_ast.cpp
        compile/test_parser.cpp
        compile/test_astvisitor.cpp
        compile/test_codegen.cpp
        compile/test_compiler.cpp
        # bytecode
        bytecode/test_code.cpp
        bytecode/test_codeunit.cpp
        bytecode/test_disassembler.cpp
        # runtime
        runtime/test_ariavm.cpp
        runtime/test_execute.cpp
        runtime/test_interpret.cpp
        runtime/test_interpreter.cpp
        runtime/test_nativecallinfo.cpp
        runtime/test_stdlib_fs.cpp
        # object
        object/test_object.cpp
        object/test_objboundmethod.cpp
        object/test_objclass.cpp
        object/test_objfunction.cpp
        object/test_objfnproto.cpp
        object/test_objinstance.cpp
        object/test_objiterator.cpp
        object/test_objlist.cpp
        object/test_objmap.cpp
        object/test_objmodule.cpp
        object/test_objfunction_native.cpp
        object/test_objexception.cpp
        object/test_objrange.cpp
        object/test_objstream.cpp
        object/test_objstring.cpp
        object/test_objupvalue.cpp
        # memory
        memory/test_array.cpp
        memory/test_ast_arena.cpp
        memory/test_gc.cpp
        memory/test_hashtable.cpp
        memory/test_internpool.cpp
        memory/test_shell_pool.cpp
        memory/test_stringbuilder.cpp
        # language（aria 脚本级端到端语料 runner；.aria 脚本本体见 language/ 目录）
        language/test_language_corpus.cpp
)

target_include_directories(aria_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(aria_tests PRIVATE aria_core gtest_main)

if (ARIA_OPCODE_PROFILE)
    target_sources(aria_tests PRIVATE runtime/test_opcode_profile.cpp)
endif ()

# language 语料根：runner（test_language_corpus.cpp）经该绝对路径递归发现 .aria 脚本
target_compile_definitions(aria_tests PRIVATE ARIA_LANG_CORPUS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/language")

# 仅跟踪语料路径；脚本内容与旁挂文件由 runner 在运行时读取。
file(GLOB_RECURSE aria_language_corpus_files CONFIGURE_DEPENDS LIST_DIRECTORIES false
        RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/language"
        "${CMAKE_CURRENT_SOURCE_DIR}/language/*.aria")
list(SORT aria_language_corpus_files)
string(SHA256 aria_language_corpus_fingerprint "${aria_language_corpus_files}")
configure_file(language/language_corpus_manifest.hpp.in language_corpus_manifest.hpp @ONLY)
target_include_directories(aria_tests PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

# interpreter.cpp 实现 cli_dispatch,属 CLI 层归 aria 可执行(不进 aria_core);测试需其符号,单独编入。
target_sources(aria_tests PRIVATE ${CMAKE_SOURCE_DIR}/src/interpreter.cpp)

# 标准流退出测试须运行实际的解释器入口。
add_dependencies(aria_tests aria)
set_property(SOURCE runtime/test_interpreter.cpp APPEND PROPERTY
        COMPILE_DEFINITIONS ARIA_TEST_EXECUTABLE="$<TARGET_FILE:aria>")

include(GoogleTest)
gtest_discover_tests(aria_tests DISCOVERY_MODE PRE_TEST)
