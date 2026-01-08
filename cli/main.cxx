#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <cassert>
#include <memory>
#include <string>
#include <cstdio>

#include <bf-jit.hpp>

class smart_handle {
    HANDLE handle = INVALID_HANDLE_VALUE;
public:
    smart_handle() = default;
    smart_handle(const HANDLE h) noexcept : handle{h} {}
    ~smart_handle() { CloseHandle(handle); }

    smart_handle(const smart_handle&) = delete;
    smart_handle& operator=(const smart_handle&) = delete;
    smart_handle(smart_handle&& other) noexcept : handle{std::exchange(other.handle, INVALID_HANDLE_VALUE)} {}
    smart_handle& operator=(smart_handle&& other) noexcept { std::swap(handle, other.handle); return *this; }

    HANDLE get() const noexcept { return handle; }
    bool operator==(const smart_handle&) const noexcept = default;
};

int main(int argc, const char** argv) {
    static alignas(64) char output_buffer[32 * 1024];
    [[maybe_unused]] const int setvbuf_res = std::setvbuf(stdout, output_buffer, _IOFBF, sizeof(output_buffer));
    assert(setvbuf_res == 0);

    if (argc >= 2) {
        const char* const file_path = argv[1];
        const smart_handle file_handle = CreateFileA(file_path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (file_handle == INVALID_HANDLE_VALUE) {
            assert(false);
        }
        const DWORD file_size = GetFileSize(file_handle.get(), nullptr);
        DWORD bytes_read{};
        const auto file_content = std::make_unique_for_overwrite<char[]>(file_size);
        if (ReadFile(file_handle.get(), file_content.get(), file_size, &bytes_read, nullptr) == 0) {
            assert(false);
        }
        assert(bytes_read == file_size);
        const auto tokens = bfjit::parse(std::string_view{file_content.get(), bytes_read});
        const auto jit_fn = bfjit::compile(tokens);
        const bfjit::bf_memory memory{30000 * 2, 30000};

        jit_fn.run(memory.buffer_ptr());
    } else {
        const HANDLE stdin_handle = GetStdHandle(STD_INPUT_HANDLE);
        if (stdin_handle == INVALID_HANDLE_VALUE) {
            assert(false);
        }
        DWORD bytes_read{};
        std::string bf_code;
        bf_code.reserve(4096);

        static alignas(64) char read_buffer[4096];

        [[maybe_unused]] DWORD console_mode{};
        if (GetConsoleMode(stdin_handle, &console_mode) != 0) {
            while (ReadConsoleA(stdin_handle, read_buffer, sizeof(read_buffer), &bytes_read, nullptr) != 0 && bytes_read > 0) {
                if (bytes_read == 2) {
                    assert(read_buffer[0] == '\r' && read_buffer[1] == '\n');
                    break;
                }
                bf_code.append(read_buffer, bytes_read);
            }
        } else {
            while (ReadFile(stdin_handle, read_buffer, sizeof(read_buffer), &bytes_read, nullptr) && bytes_read > 0) {
                bf_code.append(read_buffer, bytes_read);
            }
        }
        const auto tokens = bfjit::parse(bf_code);
        const auto jit_fn = bfjit::compile(tokens);
        const bfjit::bf_memory memory{4096};

        jit_fn.run(memory.buffer_ptr());
    }
    std::fflush(stdout);
}
