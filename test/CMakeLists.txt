
include(FetchContent)

FetchContent_Declare(snitch URL https://github.com/snitch-org/snitch/archive/refs/tags/v1.3.2.tar.gz SYSTEM)
FetchContent_MakeAvailable(snitch)

add_executable(bf-jit-test
    "main.cxx"
)
target_link_libraries(bf-jit-test PRIVATE snitch::snitch bf-jit)
util_add_warnings(bf-jit-test)
