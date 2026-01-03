#include <bf-jit.hpp>
#include <cassert>
#include <array>
#include <bit>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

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

}

namespace bfjit {

jit_function::jit_function(std::size_t allocation_size) {
    alloc_size = allocation_size;
    alloc_addr = VirtualAlloc(nullptr, allocation_size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}

jit_function::~jit_function() {
    if (VirtualFree(alloc_addr, 0, MEM_RELEASE) == 0) {
        assert(false);
    }
}

void jit_function::allow_function_execution() {
    assert(func_start_addr != nullptr);
    assert(func_end_addr != nullptr);

    DWORD old_protect{};
    if (VirtualProtect(func_start_addr, ptr_diff<std::size_t>(func_end_addr, func_start_addr), PAGE_EXECUTE_READ, &old_protect) == 0) {
        assert(false);
    }
}

void jit_function::set_function_start(void* start_addr) {
    if (start_addr < alloc_addr || start_addr >= alloc_addr_end()) {
        assert(false);
    }
    func_start_addr = start_addr;
}

void jit_function::set_funciton_end(void* end_addr) {
    if (end_addr < alloc_addr || end_addr >= alloc_addr_end()) {
        assert(false);
    }
    func_end_addr = end_addr;
}

void jit_function::run(std::uint8_t* bf_array) const {
    assert(bf_array != nullptr);
    assert(func_start_addr != nullptr);

    const auto jit_func = reinterpret_cast<void(*)(std::uint8_t*)>(func_start_addr);
    jit_func(bf_array);
}

std::vector<ir_token> parse(std::string_view code) noexcept {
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
    std::vector<ir_token> mul_tokens;

    for (std::size_t i = 0; i < code.size();) {
        if (code[i] == '>' || code[i] == '<') {
            const char current_ch = code[i];

            const std::size_t start = i;
            i = normalize_index(code.find_first_not_of(current_ch, i + 1));
            offset += negate_if(current_ch == '<', std::int16_t(i - start));

        } else if (code[i] == '+' || code[i] == '-') {
            const char current_ch = code[i];

            const std::size_t start = i;
            i = normalize_index(code.find_first_not_of(current_ch, i + 1));
            const std::uint8_t arg_value = negate_if<std::uint8_t>(current_ch == '-', (i - start) & 255);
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
            if (can_optimize_multiplication) {
                const std::int16_t loop_start_offset = jump_move_ptr_offsets.back();
                if (offset == loop_start_offset) {
                    loop_counter_cell_add += arg_value;
                } else {
                    if (mul_tokens.size() >= 1 && mul_tokens.back().offset == offset) {
                        mul_tokens.back().value += arg_value;
                        if (mul_tokens.back().value == 0) {
                            mul_tokens.pop_back();
                        }
                    } else {
                        mul_tokens.emplace_back(offset, mul_value, arg_value, loop_start_offset);
                    }
                }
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
            mul_tokens.clear();
        } else if (code[i] == ']') {
            const std::int16_t old_offset = offset;
            offset = jump_move_ptr_offsets.back();
            jump_move_ptr_offsets.pop_back();

            i += 1;
            // infinite loops are UB
            // [++], [---] and [[-]++] are optimized to set_value(0)
            if (can_optimize_multiplication && old_offset == offset && loop_counter_cell_add == 255 && !mul_tokens.empty()) {
                const auto loop_tok_width = std::ptrdiff_t(tokens.size() - last_loop_start);
                tokens.erase(tokens.end() - loop_tok_width, tokens.end());
                tokens.insert(tokens.end(), mul_tokens.begin(), mul_tokens.end());
                tokens.emplace_back(offset, set_value, std::uint8_t(0));
            } else if (tokens.size() >= 2
                && tokens.back().offset == old_offset && (tokens.back().type == add_value || tokens.back().type == set_value)
                && tokens[tokens.size() - 2].type == right_paren
                ) {
                assert(old_offset == offset);

                tokens.pop_back();
                tokens.pop_back();
                // remove useless operations (the result is anyway overwritten by 'set_value')
                if (tokens.size() >= 1 && tokens.back().offset == offset && (tokens.back().type == add_value || tokens.back().type == set_value)) {
                    tokens.pop_back();
                }
                tokens.emplace_back(offset, set_value, std::uint8_t{0});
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
    return tokens;
}

jit_function compile(const std::vector<ir_token>& tokens, const jit_compiler_config& cfg) noexcept {
    jit_function jit_func{8192};

    raw_memory_span code_mem{jit_func.addr(), jit_func.size_region()};

    const void* const output_fn_addr = code_mem.current();
    code_mem.write(reinterpret_cast<std::uintptr_t>(cfg.output_fn == nullptr ? &std::putchar : cfg.output_fn));
    const void* const input_fn_addr = code_mem.current();
    code_mem.write(reinterpret_cast<std::uintptr_t>(cfg.input_fn == nullptr ? &std::getchar : cfg.input_fn));

    jit_func.set_function_start(code_mem.current());

    std::vector<std::byte*> jump_op_addrs;

    // push rax
    code_mem.write(std::byte{0x50}); // ensure stack is 16-byte aligned
    // mov rdi, rcx
    code_mem.write(std::byte{0x48}, std::byte{0x89}, std::byte{0xCF}); // copy first function argument (rcx) to nonvolatile register (rdi)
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
            const auto loop_start_addr = jump_op_addrs.back();
            jump_op_addrs.pop_back();

            const std::ptrdiff_t jump_instr_disp = (code_mem.current_byte() - loop_start_addr) + 6;
            assert(std::in_range<std::int32_t>(jump_instr_disp));

            code_mem.write_at(loop_start_addr - 4, static_cast<std::int32_t>(jump_instr_disp));
            // jnz rel32
            code_mem.write(std::byte{0x0F}, std::byte{0x85}, static_cast<std::int32_t>(-jump_instr_disp));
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
        } else if (token.type == mul_value) {
            if (token.src_offset == 0) {
                // movzx eax, byte ptr [rdi]
                code_mem.write(std::byte{0x0F}, std::byte{0xB6}, std::byte{0x07});
            } else if (std::in_range<std::int8_t>(token.src_offset)) {
                // movzx eax, byte ptr [rdi + disp8]
                code_mem.write(std::byte{0x0F}, std::byte{0xB6}, std::byte{0x47}, static_cast<std::int8_t>(token.src_offset));
            } else {
                // movzx eax, byte ptr [rdi + disp32]
                code_mem.write(std::byte{0x0F}, std::byte{0xB6}, std::byte{0x87}, std::int32_t{token.src_offset});
            }
            const std::uint8_t abs_tok_value = std::uint8_t(std::abs(std::int8_t(token.value)));
            bool result_already_negated = false;
            if (abs_tok_value == 2) {
                // add al, al
                code_mem.write(std::byte{0x00}, std::byte{0xC0});
            } else if (abs_tok_value == 3) {
                // lea eax, [rax + 2*rax]
                code_mem.write(std::byte{0x8D}, std::byte{0x04}, std::byte{0x40});
            } else if (abs_tok_value != 1 && std::has_single_bit(abs_tok_value)) {
                // shl al, imm8
                code_mem.write(std::byte{0xC0}, std::byte{0xE0}, static_cast<std::uint8_t>(std::bit_width(abs_tok_value) - 1));
            } else if (abs_tok_value == 5) {
                // lea eax, [rax + 4*rax]
                code_mem.write(std::byte{0x8D}, std::byte{0x04}, std::byte{0x80});
            } else if (abs_tok_value == 6) {
                // add eax, eax
                code_mem.write(std::byte{0x01}, std::byte{0xC0});
                // lea eax, [rax + 2*rax]
                code_mem.write(std::byte{0x8D}, std::byte{0x04}, std::byte{0x40});
            } else if (token.value == 7) {
                // lea ecx, [8*rax]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0xC5}, std::int32_t{0});
                // sub ecx, eax
                code_mem.write(std::byte{0x29}, std::byte{0xC1});
            } else if (token.value == std::uint8_t(-7)) {
                // lea ecx, [8*rax]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0xC5}, std::int32_t{0});
                // sub eax, ecx
                code_mem.write(std::byte{0x29}, std::byte{0xC8});
                result_already_negated = true;
            } else if (abs_tok_value == 9) {
                // lea eax, [rax + 8*rax]
                code_mem.write(std::byte{0x8D}, std::byte{0x04}, std::byte{0xC0});
            } else if (abs_tok_value == 10) {
                // add eax, eax
                code_mem.write(std::byte{0x01}, std::byte{0xC0});
                // lea eax, [rax + 4*rax]
                code_mem.write(std::byte{0x8D}, std::byte{0x04}, std::byte{0x80});
            } else if (abs_tok_value == 11) {
                // lea ecx, [rax + 4*rax]
                code_mem.write(std::byte{0x8D}, std::byte{0x0C}, std::byte{0x80});
                // lea eax, [rax + 2*rcx]
                code_mem.write(std::byte{0x8D}, std::byte{0x04}, std::byte{0x48});
            } else if (abs_tok_value != 1) {
                // imul eax, eax, imm8
                code_mem.write(std::byte{0x6B}, std::byte{0xC0}, std::bit_cast<std::int8_t>(token.value));
                result_already_negated = true;
            }
            if (std::int8_t(token.value) < 0 && !result_already_negated) {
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
            } else if (token.value == 7) {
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
            } else {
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
            }
        }
    }
    // pop rax
    code_mem.write(std::byte{0x58});
    // ret
    code_mem.write(std::byte{0xC3});

    jit_func.set_funciton_end(code_mem.current());
    jit_func.allow_function_execution();
    return jit_func;
}

}
