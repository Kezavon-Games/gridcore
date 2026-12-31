# Lua 5.1.5, unchanged official source (https://www.lua.org/ftp/lua-5.1.5.tar.gz,
# sha256 2640fc56a795f29d28ef15e13c34a47e223960b0240e8cb0a82d9b0738695333).
# MIT license: COPYRIGHT. Same Lua version as the game (Phase 0, spike 0.2).
file(GLOB LUA51_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)
list(REMOVE_ITEM LUA51_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/lua.c ${CMAKE_CURRENT_SOURCE_DIR}/src/luac.c
     ${CMAKE_CURRENT_SOURCE_DIR}/src/print.c)
add_library(lua51 STATIC ${LUA51_SOURCES})
target_include_directories(lua51 SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_definitions(lua51 PRIVATE LUA_USE_POSIX)
target_compile_options(lua51 PRIVATE -w)  # third-party code: no project warnings
target_link_libraries(lua51 PUBLIC m)
# Lua with LUA_USE_POSIX needs POSIX functions (_longjmp, mkstemp, popen).
set_target_properties(lua51 PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
