cmake_minimum_required(VERSION 3.16)
project(Norf VERSION 0.3.0 LANGUAGES C)
include(GNUInstallDirs)
include(CTest)

add_executable(norf_embed scripts/embed.c)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/pkg.inc"
    COMMAND norf_embed "${CMAKE_CURRENT_SOURCE_DIR}/src/pkg.norf" "${CMAKE_CURRENT_BINARY_DIR}/pkg.inc"
    DEPENDS norf_embed src/pkg.norf VERBATIM)
add_executable(norf
    src/fmt.c src/pkg.c src/files.c src/lib_sqlite.c src/lib_pattern.c src/lib_server.c "${CMAKE_CURRENT_BINARY_DIR}/pkg.inc"
    src/main.c src/platform.c src/lexer.c src/compiler.c src/memory.c src/value.c
    src/operators.c src/vm.c src/stdlib.c src/lib_collections.c
    src/lib_json.c src/lib_modules.c src/lib_strings.c
    src/http_transport.c src/lib_http.c)
target_include_directories(norf PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
set_target_properties(norf PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(WIN32)
    target_link_libraries(norf PRIVATE shell32 bcrypt ws2_32)
endif()
if(MSVC)
    target_compile_options(norf PRIVATE /W4 /utf-8)
    target_compile_definitions(norf PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(norf PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(norf PRIVATE m ${CMAKE_DL_LIBS})
endif()

install(TARGETS norf RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(PROGRAMS norf-pkg DESTINATION ${CMAKE_INSTALL_BINDIR})
if(WIN32)
    install(FILES norf-pkg.cmd "${CMAKE_CURRENT_BINARY_DIR}/libcurl-x64.dll" "${CMAKE_CURRENT_BINARY_DIR}/sqlite3.dll" DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
if(BUILD_TESTING)
    add_test(NAME version COMMAND norf --version)
    set_tests_properties(version PROPERTIES PASS_REGULAR_EXPRESSION "Norf ${PROJECT_VERSION}")
    add_test(NAME arithmetic COMMAND norf -e "print(sum(range(1,101)))")
    set_tests_properties(arithmetic PROPERTIES PASS_REGULAR_EXPRESSION "5050")
    add_test(NAME imports COMMAND norf "${CMAKE_CURRENT_SOURCE_DIR}/examples/convert.norf")
    add_test(NAME closures COMMAND norf "${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/gc.norf")
    set_tests_properties(closures PROPERTIES PASS_REGULAR_EXPRESSION "42")
    if(UNIX)
        add_test(NAME suite COMMAND sh tests/run.sh "$<TARGET_FILE:norf>")
        set_tests_properties(suite PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
endif()
