#pragma once

#include <string_view>
#include <vector>
#include <cstdint>
#include <exception>
#include <stdexcept>

namespace bfjit {

struct alignas(4) ir_token {
    enum class token_type : std::uint8_t {
        move_ptr,
        add_value,
        output,
        input,
        right_paren,
        left_paren,

        set_value,
        mul_value,
        mul_prolog,
    };

    std::int16_t offset = 0;
    token_type type;
    std::uint8_t value = 0;

    bool operator==(const ir_token&) const = default;
};

class bf_memory {
public:
    bf_memory(std::size_t cells_num, std::size_t origin_offset = 0);
    ~bf_memory();

    std::uint8_t* buffer_ptr() const noexcept { return static_cast<std::uint8_t*>(bf_buffer_origin); }

private:
    void* alloc_addr = nullptr;
    std::size_t alloc_size = 0;
    void* bf_buffer_origin = nullptr;
};

class jit_function {
public:
    jit_function(std::size_t allocation_size);
    ~jit_function();

    jit_function(jit_function&&) = default;
    jit_function& operator=(jit_function&&) = default;

    void allow_function_execution();
    void* addr() const noexcept { return alloc_addr; }
    std::size_t size_region() const noexcept { return alloc_size; }

    void set_function_start(void* start_addr);
    void set_funciton_end(void* end_addr);

    void run(std::uint8_t* bf_array) const;

private:
    void* alloc_addr_end() const { return static_cast<std::uint8_t*>(alloc_addr) + alloc_size; }

    void* alloc_addr = nullptr;
    std::size_t alloc_size = 0;

    void* func_start_addr = nullptr;
    void* func_end_addr = nullptr;
};
struct jit_compiler_config {
    void (*output_fn)(char) = nullptr;
    char (*input_fn)() = nullptr;
};
class [[nodiscard]] parse_error : public std::runtime_error {
public:
    explicit parse_error(const char* const msg) : std::runtime_error(msg) {}
};

std::vector<ir_token> parse(std::string_view code);

jit_function compile(const std::vector<ir_token>& tokens, const jit_compiler_config& cfg = {}) noexcept;

}

