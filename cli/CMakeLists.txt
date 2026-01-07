
add_executable(bf-jit-cli "main.cxx")
target_link_libraries(bf-jit-cli PRIVATE bf-jit)
util_add_warnings(bf-jit-cli)
