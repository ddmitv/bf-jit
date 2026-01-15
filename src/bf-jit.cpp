#include <bf-jit.hpp>
#include <cassert>
#include <array>
#include <bit>
#include <span>
#include <cstring>
#include <stdexcept>
#include <system_error>
#include <utility>

#if __has_include(<Windows.h>)
    #define WIN32_LEAN_AND_MEAN
    #include <Windows.h>
    #define PLATFORM_WINDOWS 1
    #define PLATFORM_LINUX 0
#else
    #include <sys/mman.h>
    #define PLATFORM_WINDOWS 0
    #define PLATFORM_LINUX 1
#endif

namespace {

void advance_bytes(void*& ptr, const auto offset) {
    ptr = reinterpret_cast<std::byte*>(ptr) + offset;
}
void advance_bytes(const void*& ptr, const auto offset) {
    ptr = reinterpret_cast<const std::byte*>(ptr) + offset;
}
template<class Result = std::ptrdiff_t>
Result ptr_diff(const void* lhs_ptr, const void* rhs_ptr) {
    return static_cast<Result>(reinterpret_cast<std::uintptr_t>(lhs_ptr) - reinterpret_cast<std::uintptr_t>(rhs_ptr));
}
template<std::integral T>
constexpr T negate_if(bool condition, T value) {
    return condition ? static_cast<T>(-value) : value;
}

class raw_memory_span {
    std::uint8_t* current_ptr = nullptr;
    std::uint8_t* end_ptr = nullptr;
public:
    raw_memory_span(void* address, std::size_t size) {
        current_ptr = reinterpret_cast<std::uint8_t*>(address);
        end_ptr = current_ptr + size;
    }

    void write(const auto... args) {
        ([&]() {
            if (current_ptr >= end_ptr) {
                assert(false);
            }
            std::memcpy(current_ptr, &args, sizeof(args));
            current_ptr += sizeof(args);
        }(), ...);
    }
    void write_at(void* addr, const auto... args) {
        ([&]() {
            std::memcpy(addr, &args, sizeof(args));
            advance_bytes(addr, sizeof(args));
        }(), ...);
    }
    template<std::size_t Alignment>
    void align_to() {
        static_assert(std::has_single_bit(Alignment));
        current_ptr = reinterpret_cast<std::uint8_t*>((reinterpret_cast<std::uintptr_t>(current_ptr) + Alignment - 1) & ~(Alignment - 1));
    }

    std::intptr_t current_offset_to(const void* const ptr) const noexcept {
        return reinterpret_cast<std::intptr_t>(ptr) - reinterpret_cast<std::intptr_t>(current_ptr);
    }
    void* current() const noexcept {
        return current_ptr;
    }
    std::byte* current_byte() const noexcept {
        return reinterpret_cast<std::byte*>(current_ptr);
    }
};

constexpr std::size_t page_size = 4096;

std::size_t ceil_to_page_size(std::size_t n) {
    static_assert(std::has_single_bit(page_size));
    return (n + page_size - 1) & ~(page_size - 1);
}
[[maybe_unused]] void page_align_ptr(void*& ptr, std::size_t& size) {
    static_assert(std::has_single_bit(page_size));
    const std::uintptr_t intptr = reinterpret_cast<std::uintptr_t>(ptr);
    const std::uintptr_t aligned_intptr = intptr & ~std::uintptr_t(page_size - 1);
    const std::uintptr_t diff = intptr - aligned_intptr;
    size += diff;
    ptr = reinterpret_cast<void*>(aligned_intptr);
}

#if PLATFORM_LINUX
using sys_error_type = int;
#define SYS_VIRTUAL_ALLOC_FAILED MAP_FAILED
#elif PLATFORM_WINDOWS
using sys_error_type = DWORD;
#define SYS_VIRTUAL_ALLOC_FAILED nullptr
#endif

[[noreturn]] void throw_system_error(sys_error_type err_code, const char* context) {
    throw std::system_error(static_cast<int>(err_code), std::system_category(), context);
}

sys_error_type sys_get_last_error() noexcept {
#if PLATFORM_LINUX
    return errno;
#elif PLATFORM_WINDOWS
    return ::GetLastError();
#endif
}

enum class page_prot {
    no_access,
    read_write,
    execute,
};
consteval auto native_prot_flags(page_prot prot) {
#if PLATFORM_LINUX
    switch (prot) {
    case page_prot::no_access: return PROT_NONE;
    case page_prot::read_write: return PROT_READ | PROT_WRITE;
    case page_prot::execute: return PROT_READ | PROT_EXEC;
    }
#elif PLATFORM_WINDOWS
    switch (prot) {
    case page_prot::no_access: return PAGE_NOACCESS;
    case page_prot::read_write: return PAGE_READWRITE;
    case page_prot::execute: return PAGE_EXECUTE_READ;
    }
#endif
}

template<page_prot prot>
void* sys_virtual_alloc(std::size_t length) noexcept {
#if PLATFORM_LINUX
    return ::mmap(nullptr, length, native_prot_flags(prot), MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#elif PLATFORM_WINDOWS
    return ::VirtualAlloc(nullptr, length, MEM_COMMIT | MEM_RESERVE, native_prot_flags(prot));
#endif
}

template<page_prot prot>
bool sys_memory_protect(void* addr, std::size_t size) noexcept {
#if PLATFORM_LINUX
    // for linux, addr must be aligned to a page boundary
    page_align_ptr(addr, size);
    return ::mprotect(addr, size, native_prot_flags(prot)) != -1;
#elif PLATFORM_WINDOWS
    DWORD old_protect{};
    return ::VirtualProtect(addr, size, native_prot_flags(prot), &old_protect) != 0;
#endif
}

bool sys_virtual_dealloc(void* addr, [[maybe_unused]] std::size_t size) noexcept {
#if PLATFORM_LINUX
    return ::munmap(addr, size) == 0;
#elif PLATFORM_WINDOWS
    return ::VirtualFree(addr, 0, MEM_RELEASE) != 0;
#endif
}

}

namespace bfjit {

bf_memory::bf_memory(std::size_t cells_num, std::size_t origin_offset) {
    const std::size_t guard_zone_size = page_size * 1;

    const std::size_t data_zone_size = ceil_to_page_size(cells_num);
    const std::size_t final_size = guard_zone_size + data_zone_size + guard_zone_size;
    alloc_size = final_size;
    alloc_addr = sys_virtual_alloc<page_prot::no_access>(final_size);
    if (alloc_addr == SYS_VIRTUAL_ALLOC_FAILED) {
        throw_system_error(sys_get_last_error(), "memory allocation failed");
    }

    void* const data_zone_ptr = static_cast<std::byte*>(alloc_addr) + guard_zone_size;
    [[maybe_unused]] void* const right_guard_zone_ptr = static_cast<std::byte*>(alloc_addr) + final_size - guard_zone_size;

    if (!sys_memory_protect<page_prot::read_write>(data_zone_ptr, data_zone_size)) {
        const sys_error_type last_err = sys_get_last_error();
        sys_virtual_dealloc(alloc_addr, alloc_size);
        throw_system_error(last_err, "memory protection failed");
    }
    bf_buffer_origin = static_cast<std::byte*>(data_zone_ptr) + origin_offset;
    if (bf_buffer_origin >= right_guard_zone_ptr) {
        sys_virtual_dealloc(alloc_addr, alloc_size);
        throw std::out_of_range("buffer origin offset is out of bounds");
    }
}

bf_memory::~bf_memory() {
    [[maybe_unused]] const bool res = sys_virtual_dealloc(alloc_addr, alloc_size);
    assert(res);
}

jit_function::jit_function(std::size_t allocation_size) {
    alloc_size = allocation_size;
    alloc_addr = sys_virtual_alloc<page_prot::read_write>(allocation_size);
    if (alloc_addr == SYS_VIRTUAL_ALLOC_FAILED) {
        throw_system_error(sys_get_last_error(), "memory allocation failed");
    }
}

jit_function::~jit_function() {
    [[maybe_unused]] const bool res = sys_virtual_dealloc(alloc_addr, alloc_size);
    assert(res);
}

void jit_function::allow_function_execution() {
    if (func_start_addr == nullptr || func_end_addr == nullptr) {
        throw std::logic_error("function boundaries not set");
    }
    const std::size_t func_bytes_size = ptr_diff<std::size_t>(func_end_addr, func_start_addr);
    if (!sys_memory_protect<page_prot::execute>(func_start_addr, func_bytes_size)) {
        throw_system_error(sys_get_last_error(), "memory protection failed");
    }
}

void jit_function::set_function_start(void* start_addr) {
    if (start_addr < alloc_addr || start_addr >= alloc_addr_end()) {
        throw std::out_of_range("function start address is out of allocated memory bounds");
    }
    func_start_addr = start_addr;
}

void jit_function::set_funciton_end(void* end_addr) {
    if (end_addr < alloc_addr || end_addr >= alloc_addr_end()) {
        throw std::out_of_range("function end address is out of allocated memory bounds");
    }
    func_end_addr = end_addr;
}

void jit_function::run(std::uint8_t* bf_array) const {
    if (bf_array == nullptr) {
        throw std::invalid_argument("bf_array cannot be null");
    }
    if (func_start_addr == nullptr || func_end_addr == nullptr) {
        throw std::logic_error("function boundaries not set");
    }

    const auto jit_func = reinterpret_cast<void(*)(std::uint8_t*)>(func_start_addr);
    jit_func(bf_array);
}

std::vector<ir_token> parse(std::string_view code) {
    using enum ir_token::token_type;

    const auto normalize_index = [&](std::size_t idx) {
        return idx == std::string_view::npos ? code.size() : idx;
    };

    std::vector<ir_token> tokens;
    std::vector<std::int16_t> jump_move_ptr_offsets;
    std::int16_t offset = 0;

    bool can_optimize_multiplication = false;
    std::uint8_t loop_counter_cell_add = 0;
    std::size_t last_loop_start = 0;

    for (std::size_t i = 0; i < code.size();) {
        if (code[i] == '>' || code[i] == '<') {
            const char current_ch = code[i];

            const std::size_t end_pos = normalize_index(code.find_first_not_of(current_ch, i + 1));
            offset += negate_if(current_ch == '<', std::int16_t(end_pos - i));
            i = end_pos;
        } else if (code[i] == '+' || code[i] == '-') {
            const char current_ch = code[i];

            const std::size_t end_pos = normalize_index(code.find_first_not_of(current_ch, i + 1));
            const std::uint8_t arg_value = negate_if<std::uint8_t>(current_ch == '-', (end_pos - i) & 255);
            i = end_pos;
            if (tokens.size() > 0 && tokens.back().type == add_value && tokens.back().offset == offset) {
                // merge previous addition/subtraction operation
                tokens.back().value += arg_value;
                if (tokens.back().value == 0) {
                    tokens.pop_back();
                }
            } else if (tokens.size() > 0 && tokens.back().type == set_value && tokens.back().offset == offset) {
                // merge set_value and add_value
                tokens.back().value += arg_value;
            } else {
                tokens.emplace_back(offset, add_value, arg_value);
            }
            if (can_optimize_multiplication && offset == jump_move_ptr_offsets.back()) {
                loop_counter_cell_add += arg_value;
            }
        } else if (code[i] == '.') {
            i += 1;
            tokens.emplace_back(offset, output);
            can_optimize_multiplication = false;
        } else if (code[i] == ',') {
            i += 1;
            if (tokens.size() >= 1 && tokens.back().offset == offset && (tokens.back().type == add_value || tokens.back().type == set_value)) {
                // remove useless operations (the result is anyway overwritten by ',')
                tokens.pop_back();
            }
            tokens.emplace_back(offset, input);
            can_optimize_multiplication = false;
        } else if (code[i] == '[') {
            i += 1;
            last_loop_start = tokens.size();
            tokens.emplace_back(offset, right_paren);
            jump_move_ptr_offsets.emplace_back(offset);

            can_optimize_multiplication = true;
            loop_counter_cell_add = 0;
        } else if (code[i] == ']') {
            if (jump_move_ptr_offsets.empty()) {
                throw parse_error{"unmatched ["};
            }
            const std::int16_t old_offset = offset;
            offset = jump_move_ptr_offsets.back();
            jump_move_ptr_offsets.pop_back();

            i += 1;
            if (tokens.size() >= 2
                && tokens.back().offset == old_offset && (tokens.back().type == add_value || tokens.back().type == set_value)
                && tokens[tokens.size() - 2].type == right_paren
                ) {
                // infinite loops are UB
                // [++], [---] and [[-]++] are optimized to set_value(0)
                assert(old_offset == offset);

                tokens.pop_back();
                tokens.pop_back();
                // remove useless operations (the result is anyway overwritten by 'set_value')
                if (tokens.size() >= 1 && tokens.back().offset == offset && (tokens.back().type == add_value || tokens.back().type == set_value)) {
                    tokens.pop_back();
                }
                tokens.emplace_back(offset, set_value, std::uint8_t{0});
            } else if (can_optimize_multiplication && old_offset == offset && loop_counter_cell_add == 255) {
                // optimizes copy/multiplication loops with mul_value and mul_prolog tokens
                // for example, [>+>+++<<-] is converted to {mul_prolog@0, mul_value(1)@1, mul_value(3)@2}
                assert(tokens[last_loop_start].type == right_paren);
                tokens[last_loop_start] = ir_token{offset, mul_prolog};

                auto src_it = tokens.begin() + std::ptrdiff_t(last_loop_start) + 1;
                auto dest_it = src_it;
                while (true) {
                    if (src_it->offset == offset) {
                        src_it += 1;
                    }
                    if (src_it == tokens.end()) { break; }
                    *dest_it = *src_it;
                    dest_it->type = mul_value;
                    src_it += 1;
                    dest_it += 1;
                    if (src_it == tokens.end()) { break; }
                }
                assert(dest_it != tokens.end());
                *dest_it = ir_token{offset, set_value, std::uint8_t{0}};
                tokens.erase(dest_it + 1, tokens.end());
                assert(tokens.back().type == set_value);
            } else {
                if (old_offset != offset) {
                    tokens.emplace_back(std::int16_t(old_offset - offset), move_ptr);
                }
                tokens.emplace_back(offset, left_paren);
            }
            can_optimize_multiplication = false;
        } else {
            // ignore other symbols
            i += 1;
        }
    }
    if (jump_move_ptr_offsets.size() != 0) {
        throw parse_error{"unmatched ]"};
    }
    return tokens;
}

jit_function compile(const std::vector<ir_token>& tokens, const jit_compiler_config& cfg) noexcept {
    const std::size_t func_allocation_size = tokens.size() * 15 /*max token size: mul_value(+-7)@disp32*/ + 64 /*function data, prologue and epilogue*/;
    jit_function jit_func{func_allocation_size};

    const void* const output_fn = cfg.output_fn == nullptr ?
        reinterpret_cast<const void*>(&std::putchar) : reinterpret_cast<const void*>(cfg.output_fn);
    const void* const input_fn = cfg.input_fn == nullptr ?
        reinterpret_cast<const void*>(&std::getchar) : reinterpret_cast<const void*>(cfg.input_fn);

    raw_memory_span code_mem{jit_func.addr(), jit_func.size_region()};

    const void* const output_fn_addr = code_mem.current();
    code_mem.write(reinterpret_cast<std::uintptr_t>(output_fn));
    const void* const input_fn_addr = code_mem.current();
    code_mem.write(reinterpret_cast<std::uintptr_t>(input_fn));

    std::vector<std::byte*> jump_op_addrs;

    code_mem.align_to<32>(); // avoid I-caching first bytes required for output_fn and input_fn pointers
    jit_func.set_function_start(code_mem.current());
#if PLATFORM_WINDOWS
    // ensure stack is 16-byte aligned + allocate 32 bytes for shadow space
    // sub rsp, 40
    code_mem.write(std::byte{0x48}, std::byte{0x83}, std::byte{0xEC}, std::int8_t{40});
    // copy first function argument (rcx) to nonvolatile register (rdi)
    // mov rdi, rcx
    code_mem.write(std::byte{0x48}, std::byte{0x89}, std::byte{0xCF});
#elif PLATFORM_LINUX
    // ensure stack is 16-byte aligned
    // sub rsp, 8
    code_mem.write(std::byte{0x48}, std::byte{0x83}, std::byte{0xEC}, std::int8_t{8});
#endif
    for (const auto& token : tokens) {
        using enum ir_token::token_type;

        if (token.type == add_value) {
            if (token.offset == 0) {
                // add byte ptr [rdi], imm8
                code_mem.write(std::byte{0x80}, std::byte{0x07}, std::uint8_t{token.value});
            } else if (std::in_range<std::int8_t>(token.offset)) {
                // add byte ptr [rdi + disp8], imm8
                code_mem.write(std::byte{0x80}, std::byte{0x47}, static_cast<std::int8_t>(token.offset), std::uint8_t{token.value});
            } else {
                // add byte ptr [rdi + disp32], imm8
                code_mem.write(std::byte{0x80}, std::byte{0x87}, std::int32_t{token.offset}, std::uint8_t{token.value});
            }
        } else if (token.type == move_ptr) {
            assert(token.offset != 0);
            if (std::in_range<std::int8_t>(token.offset)) {
                // add rdi, imm8
                code_mem.write(std::byte{0x48}, std::byte{0x83}, std::byte{0xC7}, static_cast<std::int8_t>(token.offset));
            } else if (token.offset == 128) {
                // sub rdi, -128
                code_mem.write(std::byte{0x48}, std::byte{0x83}, std::byte{0xEF}, std::byte{0x80});
            } else {
                // add rdi, imm32
                code_mem.write(std::byte{0x48}, std::byte{0x81}, std::byte{0xC7}, std::int32_t{token.offset});
            }
        } else if (token.type == output) {
            if (token.offset == 0) {
                // movzx ecx, byte ptr [rdi]
                code_mem.write(std::byte{0x0F}, std::byte{0xB6}, std::byte{0x0F});
            } else if (std::in_range<std::int8_t>(token.offset)) {
                // movzx ecx, byte ptr [rdi + disp8]
                code_mem.write(std::byte{0x0F}, std::byte{0xB6}, std::byte{0x4F}, static_cast<std::int8_t>(token.offset));
            } else {
                // movzx ecx, byte ptr [rdi + disp32]
                code_mem.write(std::byte{0x0F}, std::byte{0xB6}, std::byte{0x8F}, std::int32_t{token.offset});
            }
            // call [rip + offset putchar_addr]
            code_mem.write(std::byte{0xFF}, std::byte{0x15}, static_cast<std::int32_t>(code_mem.current_offset_to(output_fn_addr) - 6));
        } else if (token.type == input) {
            // call [rip + offset getchar_addr]
            code_mem.write(std::byte{0xFF}, std::byte{0x15}, static_cast<std::int32_t>(code_mem.current_offset_to(input_fn_addr) - 6));
            if (token.offset == 0) {
                // mov byte ptr [rdi], al
                code_mem.write(std::byte{0x88}, std::byte{0x07});
            } else if (std::in_range<std::int8_t>(token.offset)) {
                // mov byte ptr [rdi + disp8], al
                code_mem.write(std::byte{0x88}, std::byte{0x47}, static_cast<std::int8_t>(token.offset));
            } else {
                // mov byte ptr [rdi + disp32], al
                code_mem.write(std::byte{0x88}, std::byte{0x87}, std::int32_t{token.offset});
            }
        } else if (token.type == right_paren) {
            if (token.offset == 0) {
                // cmp byte ptr [rdi], 0
                code_mem.write(std::byte{0x80}, std::byte{0x3F}, std::byte{0x00});
            } else if (std::in_range<std::int8_t>(token.offset)) {
                // cmp byte ptr [rdi + disp8], 0
                code_mem.write(std::byte{0x80}, std::byte{0x7F}, static_cast<std::uint8_t>(token.offset), std::byte{0x00});
            } else {
                // cmp byte ptr [rdi + disp32], 0
                code_mem.write(std::byte{0x80}, std::byte{0xBF}, std::int32_t{token.offset}, std::byte{0x00});
            }
            // jz rel32
            code_mem.write(std::byte{0x0F}, std::byte{0x84}, std::uint32_t{0xBBBBBBBB});

            jump_op_addrs.push_back(code_mem.current_byte());
        } else if (token.type == left_paren) {
            if (token.offset == 0) {
                // cmp byte ptr [rdi], 0
                code_mem.write(std::byte{0x80}, std::byte{0x3F}, std::byte{0x00});
            } else if (std::in_range<std::int8_t>(token.offset)) {
                // cmp byte ptr [rdi + disp8], 0
                code_mem.write(std::byte{0x80}, std::byte{0x7F}, static_cast<std::int8_t>(token.offset), std::byte{0x00});
            } else {
                // cmp byte ptr [rdi + disp32], 0
                code_mem.write(std::byte{0x80}, std::byte{0xBF}, std::int32_t{token.offset}, std::byte{0x00});
            }
            assert(!jump_op_addrs.empty());
            const auto loop_start_addr = jump_op_addrs.back();
            jump_op_addrs.pop_back();

            const std::ptrdiff_t jump_width = code_mem.current_byte() - loop_start_addr;

            // we need to find where the most optimal size of jump instruction can be used.
            // in x86_64 jump instruction have two variants: short and near.
            // short jump is be encoded with 2 bytes and near jump is with 6 bytes.
            // 
            // let H be the distance between end of last jump instruction and start of current jump instruction,
            // let K be the size of current jump instruction and let X be jump dispatch.
            // {last jump} ==================== {current jump}
            //             { ------- H ------ } { --- K ---- }
            //             { ------------- X --------------- }
            // thus, X = H + K.
            // since K is the size of jump instruction, 
            //     { 2, if X <= 128;
            // K = { 6, if X > 128.
            // which gives us a recursive equation (because X is used in K definition, and in X definition, K is used)
            // case 1: X <= 128
            // X = H + 2 -> H + 2 <= 128 <=> H <= 126
            // case 2: X > 128
            // X = H + 6 -> H + 6 > 128 <=> H > 122
            // in interval (122, 126] exists two solutions.
            // lets pick the most optimal one: case 1.
            // and, the final equation becomes:
            //     { H + 2, if H <= 126;
            // X = { H + 6, if H > 126.
            const bool is_short_jump = jump_width <= 126;
            const std::ptrdiff_t jump_disp = is_short_jump ? jump_width + 2 : jump_width + 6;

            code_mem.write_at(loop_start_addr - 4, static_cast<std::int32_t>(jump_disp));
            if (is_short_jump) {
                assert(std::in_range<std::int8_t>(-jump_disp));
                // jnz rel8
                code_mem.write(std::byte{0x75}, static_cast<std::int8_t>(-jump_disp));
            } else {
                assert(std::in_range<std::int32_t>(-jump_disp));
                // jnz rel32
                code_mem.write(std::byte{0x0F}, std::byte{0x85}, static_cast<std::int32_t>(-jump_disp));
            }
        } else if (token.type == set_value) {
            if (token.offset == 0) {
                // mov byte ptr [rdi], imm8
                code_mem.write(std::byte{0xC6}, std::byte{0x07}, std::uint8_t{token.value});
            } else if (std::in_range<std::int8_t>(token.offset)) {
                // mov byte ptr [rdi + disp8], imm8
                code_mem.write(std::byte{0xC6}, std::byte{0x47}, static_cast<std::int8_t>(token.offset), std::uint8_t{token.value});
            } else {
                // mov byte ptr [rdi + disp32], imm8
                code_mem.write(std::byte{0xC6}, std::byte{0x87}, std::int32_t{token.offset}, std::uint8_t{token.value});
            }
        } else if (token.type == mul_prolog) {
            // note: it's possible to remove set_value token from end of the mul seq and replace it with mov operation
            // in mul_prolog token. it would look like this:
            // movzx eax, byte ptr [rdi + disp]
            // mov byte ptr [rdi + disp], 0
            // but, llvm-mca shows that it's actually slower to do this way: https://godbolt.org/z/f3188d6E5
            if (token.offset == 0) {
                // movzx eax, byte ptr [rdi]
                code_mem.write(std::byte{0x0F}, std::byte{0xB6}, std::byte{0x07});
            } else if (std::in_range<std::int8_t>(token.offset)) {
                // movzx eax, byte ptr [rdi + disp8]
                code_mem.write(std::byte{0x0F}, std::byte{0xB6}, std::byte{0x47}, static_cast<std::int8_t>(token.offset));
            } else {
                // movzx eax, byte ptr [rdi + disp32]
                code_mem.write(std::byte{0x0F}, std::byte{0xB6}, std::byte{0x87}, std::int32_t{token.offset});
            }
        } else if (token.type == mul_value) {
            const std::uint8_t abs_value = std::uint8_t(std::abs(std::int8_t(token.value)));
            bool result_already_negated = false;
            if (abs_value == 1) {
                // do nothing
            } else if (abs_value == 2) {
                // lea ecx, [rax + rax*1]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0x00});
            } else if (abs_value == 3) {
                // lea ecx, [rax + rax*4]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0x40});
            } else if (abs_value == 4) {
                // lea ecx, [rax*4 + 0]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0x85}, std::int32_t{0});
            } else if (abs_value == 5) {
                // lea ecx, [rax + rax*4]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0x80});
            } else if (abs_value == 6) {
                // lea ecx, [rax + rax*1]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0x00});
                // lea ecx, [rcx + rcx*2]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0x49});
            } else if (abs_value == 7) {
                // lea ecx, [rax*8 + 0]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0xC5}, std::int32_t{0});
                // sub ecx, eax
                code_mem.write(std::byte{0x29}, std::byte{0xC1});
            } else if (abs_value == 8) {
                // lea ecx, [rax*8 + 0]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0xC5}, std::int32_t{0});
            } else if (abs_value == 9) {
                // lea ecx, [rax + rax*8]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0xC0});
            } else if (abs_value == 10) {
                // lea ecx, [rax + rax*1]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0x00});
                // lea ecx, [rcx + rcx*4]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0x89});
            } else if (abs_value == 11) {
                // lea ecx, [rax + rax*4]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0x80});
                // lea ecx, [rax + rcx*2]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0x48});
            } else if (std::has_single_bit(abs_value)) {
                // mov ecx, eax
                code_mem.write(std::byte{0x89}, std::byte{0xC1});
                // shl cl, imm8
                const std::uint8_t shift_by = static_cast<std::uint8_t>(std::bit_width(abs_value) - 1);
                code_mem.write(std::byte{0xC0}, std::byte{0xE1}, shift_by);
            } else {
                // imul ecx, eax, imm8
                code_mem.write(std::byte{0x6B}, std::byte{0xC8}, std::bit_cast<std::int8_t>(token.value));
                result_already_negated = true;
            }

            if (token.value == 1) {
                if (token.offset == 0) {
                    // add byte ptr [rdi], al
                    code_mem.write(std::byte{0x00}, std::byte{0x07});
                } else if (std::in_range<std::int8_t>(token.offset)) {
                    // add byte ptr [rdi + disp8], al
                    code_mem.write(std::byte{0x00}, std::byte{0x47}, static_cast<std::int8_t>(token.offset));
                } else {
                    // add byte ptr [rdi + disp32], al
                    code_mem.write(std::byte{0x00}, std::byte{0x87}, std::int32_t{token.offset});
                }
            } else if (token.value == 255) {
                if (token.offset == 0) {
                    // sub byte ptr [rdi], al
                    code_mem.write(std::byte{0x28}, std::byte{0x07});
                } else if (std::in_range<std::int8_t>(token.offset)) {
                    // sub byte ptr [rdi + disp8], al
                    code_mem.write(std::byte{0x28}, std::byte{0x47}, static_cast<std::int8_t>(token.offset));
                } else {
                    // sub byte ptr [rdi + disp32], al
                    code_mem.write(std::byte{0x28}, std::byte{0x87}, std::int32_t{token.offset});
                }
            } else if (std::int8_t(token.value) < 0 && !result_already_negated) {
                if (token.offset == 0) {
                    // sub byte ptr [rdi], cl
                    code_mem.write(std::byte{0x28}, std::byte{0x0F});
                } else if (std::in_range<std::int8_t>(token.offset)) {
                    // sub byte ptr [rdi + disp8], cl
                    code_mem.write(std::byte{0x28}, std::byte{0x4F}, static_cast<std::int8_t>(token.offset));
                } else {
                    // sub byte ptr [rdi + disp32], cl
                    code_mem.write(std::byte{0x28}, std::byte{0x8F}, std::int32_t{token.offset});
                }
            } else {
                if (token.offset == 0) {
                    // add byte ptr [rdi], cl
                    code_mem.write(std::byte{0x00}, std::byte{0x0F});
                } else if (std::in_range<std::int8_t>(token.offset)) {
                    // add byte ptr [rdi + disp8], cl
                    code_mem.write(std::byte{0x00}, std::byte{0x4F}, static_cast<std::int8_t>(token.offset));
                } else {
                    // add byte ptr [rdi + disp32], cl
                    code_mem.write(std::byte{0x00}, std::byte{0x8F}, std::int32_t{token.offset});
                }
            }
        }
    }
#if PLATFORM_WINDOWS
    // add rsp, 40
    code_mem.write(std::byte{0x48}, std::byte{0x83}, std::byte{0xC4}, std::int8_t{40});
#elif PLATFORM_LINUX
    // add rsp, 8
    code_mem.write(std::byte{0x48}, std::byte{0x83}, std::byte{0xC4}, std::int8_t{8});
#endif
    // ret
    code_mem.write(std::byte{0xC3});

    jit_func.set_funciton_end(code_mem.current());
    // note: since the generator code only runs in x86_64 and x86_64 usually have
    // seperate caches for instructions (I-cache) and data (D-cache) call to may be omitted FlushInstructionCache/__builtin___clear_cache
    // (let's hope this doesn't break anything in the future)
    jit_func.allow_function_execution();
    return jit_func;
}

}
