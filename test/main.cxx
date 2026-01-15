#include <snitch/snitch.hpp>
#include <bf-jit.hpp>
#include <algorithm>
#include <string>
#include <cassert>
#include <cstring>

// https://esolangs.org/wiki/Brainfuck_algorithms
// https://esolangs.org/wiki/Brainfuck
// https://copy.sh/brainfuck/

namespace snitch {
    bool append(small_string_span ss, const bfjit::ir_token& tok) {
        using enum bfjit::ir_token::token_type;
        switch (tok.type) {
        case move_ptr: return append(ss, "move_ptr(", tok.offset, ")@", tok.offset);
        case add_value: return append(ss, "add_value(", std::int8_t(tok.value), ")@", tok.offset);
        case output: return append(ss, "output@", tok.offset);
        case input: return append(ss, "input@", tok.offset);
        case right_paren: return append(ss, "right_paren@", tok.offset);
        case left_paren: return append(ss, "left_paren@", tok.offset);
        case set_value: return append(ss, "set_value(", tok.value, ")@", tok.offset);
        case mul_value: return append(ss, "mul_value(", tok.value, ")@", tok.offset);
        case mul_prolog: return append(ss, "mul_prolog@", tok.offset);
        default: return false;
        }
    }
}

namespace snitch::matchers {

template<std::size_t N>
struct check_bf_array_state {
    const std::uint8_t (&list)[N];

    explicit check_bf_array_state(const std::uint8_t (&li)[N]) : list{li} {}

    template<std::size_t M>
    bool match(const std::uint8_t (&array)[M]) const noexcept {
        return std::equal(std::begin(list), std::end(list), std::begin(array));
    }
    template<std::size_t M>
    snitch::small_string<snitch::max_message_length> describe_match(const std::uint8_t (&array)[M], snitch::matchers::match_status status) const noexcept {
        snitch::small_string<snitch::max_message_length> description_buffer;
    
        std::size_t mismatch_index = 0;
        bool found_mismatch = false;
    
        std::size_t compare_size = (N < M) ? N : M;
        for (std::size_t i = 0; i < compare_size; ++i) {
            if (array[i] != list[i]) {
                mismatch_index = i;
                found_mismatch = true;
                break;
            }
        }
        if (!found_mismatch && N != compare_size) {
            found_mismatch = true;
            mismatch_index = compare_size;
        }
        if (status == match_status::matched) {
            append_or_truncate(description_buffer, "array starts with {");
            for (std::size_t i = 0; i < N; ++i) {
                if (i > 0) append_or_truncate(description_buffer, ", ");
                append_or_truncate(description_buffer, static_cast<int>(list[i]));
            }
            append_or_truncate(description_buffer, "}");
        } else {
            append_or_truncate(description_buffer, "expected array to start with {");
            for (std::size_t i = 0; i < N; ++i) {
                if (i > 0) append_or_truncate(description_buffer, ", ");
                append_or_truncate(description_buffer, static_cast<int>(list[i]));
            }
            append_or_truncate(description_buffer, "}");
        
            if (found_mismatch) {
                if (mismatch_index < compare_size) {
                    append_or_truncate(description_buffer, 
                        " but at index ", mismatch_index, 
                        " found ", static_cast<int>(array[mismatch_index]), 
                        " (expected ", static_cast<int>(list[mismatch_index]), ")");
                } else if (mismatch_index < N) {
                    append_or_truncate(description_buffer, 
                        " but array is too short (size ", M, 
                        " < expected size ", N, ")");
                } else {
                    append_or_truncate(description_buffer, 
                        " but array only has ", compare_size, 
                        " elements (expected at least ", N, ")");
                }
                append_or_truncate(description_buffer, "; actual array: {");
                std::size_t context_end = (mismatch_index + 3 < compare_size) ? 
                                          mismatch_index + 3 : compare_size;
                for (std::size_t i = 0; i < context_end; ++i) {
                    if (i > 0) append_or_truncate(description_buffer, ", ");
                    append_or_truncate(description_buffer, static_cast<int>(array[i]));
                    if (i == mismatch_index) {
                        append_or_truncate(description_buffer, "*");
                    }
                }
                if (context_end < compare_size) {
                    append_or_truncate(description_buffer, ", ...");
                }
                append_or_truncate(description_buffer, "}");
            } else {
                append_or_truncate(description_buffer, " but got unexpected mismatch");
            }
        }
        return description_buffer;
    }
};

template<std::size_t N>
check_bf_array_state(const std::uint8_t (&)[N]) -> check_bf_array_state<N>;

template<std::size_t N>
struct check_ir_tokens {
    const bfjit::ir_token (&expected)[N];

    explicit check_ir_tokens(const bfjit::ir_token (&expected_)[N]) : expected(expected_) {}

    bool match(const std::vector<bfjit::ir_token>& actual) const noexcept {
        if (actual.size() != N) {
            return false;
        }
        for (size_t i = 0; i < actual.size(); ++i) {
            if (actual[i] != expected[i]) {
                return false;
            }
        }
        return true;
    }

    snitch::small_string<snitch::max_message_length> describe_match(const std::vector<bfjit::ir_token>& actual, match_status status) const noexcept {
        snitch::small_string<snitch::max_message_length> description_buffer;
        
        if (status == match_status::matched) {
            append_or_truncate(description_buffer, "tokens matched expected list");
        } else {
            if (actual.size() != N) {
                append_or_truncate(description_buffer, 
                    "expected ", N, " tokens but got ", actual.size(), " tokens");
            } else {
                std::size_t mismatch_index = 0;
                bool found_mismatch = false;
                
                for (size_t i = 0; i < actual.size(); ++i) {
                    if (actual[i] != expected[i]) {
                        mismatch_index = i;
                        found_mismatch = true;
                        break;
                    }
                }
                
                if (found_mismatch) {
                    append_or_truncate(description_buffer, 
                        "token mismatch at index ", mismatch_index, ": ");
                    
                    small_string<64> expected_str;
                    snitch::append(expected_str, expected[mismatch_index]);
                    
                    small_string<64> actual_str;
                    snitch::append(actual_str, actual[mismatch_index]);
                    
                    append_or_truncate(description_buffer, 
                        "expected ", expected_str, " but got ", actual_str);
                } else {
                    append_or_truncate(description_buffer, 
                        "unexpected token mismatch");
                }
            }
            
            append_or_truncate(description_buffer, "\nExpected tokens: [");
            for (size_t i = 0; i < N; ++i) {
                if (i > 0) append_or_truncate(description_buffer, ", ");
                small_string<64> tok_str;
                snitch::append(tok_str, expected[i]);
                append_or_truncate(description_buffer, tok_str);
            }
            append_or_truncate(description_buffer, "]\nActual tokens: [");
            for (size_t i = 0; i < actual.size(); ++i) {
                if (i > 0) append_or_truncate(description_buffer, ", ");
                small_string<64> tok_str;
                snitch::append(tok_str, actual[i]);
                append_or_truncate(description_buffer, tok_str);
            }
            append_or_truncate(description_buffer, "]");
        }
        
        return description_buffer;
    }
};

template<std::size_t N>
check_ir_tokens(const bfjit::ir_token (&)[N]) -> check_ir_tokens<N>;

}

namespace {

using bf_array_type = std::uint8_t[1024];

bf_array_type& exec_bf(std::string_view code) {
    static bf_array_type bf_array{};
    std::memset(bf_array, 0x00, sizeof(bf_array));

    const auto tokens = bfjit::parse(code);
    bfjit::compile(tokens).run(bf_array);

    return bf_array;
}
std::string_view io_exec_bf(std::string_view input, std::string_view code) {
    static bf_array_type bf_array{};

    static char input_chars[1024]{};
    static std::size_t input_chars_pos = 0;
    static char output_chars[1024]{};
    static std::size_t output_chars_pos = 0;

    std::memset(bf_array, 0x00, sizeof(bf_array));

    std::memcpy(input_chars, input.data(), input.size());
    std::memset(input_chars + input.size(), 0x00, sizeof(input_chars) - input.size());
    input_chars_pos = 0;
    std::memset(output_chars, 0x00, sizeof(output_chars));
    output_chars_pos = 0;

    const auto tokens = bfjit::parse(code);
    auto jit_fn = bfjit::compile(tokens, {
        .output_fn = [](char ch) {
            assert(output_chars_pos < sizeof(output_chars));
            output_chars[output_chars_pos++] = ch;
        },
        .input_fn = []() -> char {
            assert(input_chars_pos < sizeof(input_chars));
            return input_chars[input_chars_pos++];
        }
    });
    jit_fn.run(bf_array);

    return std::string_view{output_chars, output_chars_pos};
}

using snitch::matchers::check_ir_tokens;

TEST_CASE("basic", "[parse]") {
    using enum bfjit::ir_token::token_type;

    auto tokens = bfjit::parse("><+-.,[]");

    CHECK_THAT(tokens, check_ir_tokens{{
        {0, output},
        {0, input},
        {0, right_paren},
        {0, left_paren},
    }});
}
TEST_CASE("compressed tokens", "[parse]") {
    using enum bfjit::ir_token::token_type;

    auto tokens = bfjit::parse("++<<<+++-----...,,[+++--]");
    CHECK_THAT(tokens, check_ir_tokens{{
        {0, add_value, 2},
        {-3, add_value, 254},
        {-3, output},
        {-3, output},
        {-3, output},
        {-3, input},
        {-3, input},
        {-3, set_value, 0},
    }});
}

TEST_CASE("inc/dec overflow", "[parse]") {
    using enum bfjit::ir_token::token_type;
    std::vector<bfjit::ir_token> tokens;
    {
        tokens = bfjit::parse(std::string(254, '+'));
        CHECK_THAT(tokens, check_ir_tokens{{
            {0, add_value, 254}
        }});
        tokens = bfjit::parse(std::string(254, '-'));
        CHECK_THAT(tokens, check_ir_tokens{{
            {0, add_value, 2}
        }});
    }
    {
        tokens = bfjit::parse(std::string(256, '+'));
        CHECK_THAT(tokens, check_ir_tokens{{
            {0, add_value, 0}
        }});
        tokens = bfjit::parse(std::string(256, '-'));
        CHECK_THAT(tokens, check_ir_tokens{{
            {0, add_value, 0}
        }});
    }
    {
        tokens = bfjit::parse(std::string(257, '+'));
        CHECK_THAT(tokens, check_ir_tokens{{
            {0, add_value, 1}
        }});
        tokens = bfjit::parse(std::string(257, '-'));
        CHECK_THAT(tokens, check_ir_tokens{{
            {0, add_value, 255}
        }});
    }
    {
        tokens = bfjit::parse(std::string(267, '+'));
        CHECK_THAT(tokens, check_ir_tokens{{
            {0, add_value, 11}
        }});
        tokens = bfjit::parse(std::string(267, '-'));
        CHECK_THAT(tokens, check_ir_tokens{{
            {0, add_value, 245}
        }});
    }
}

TEST_CASE("loops", "[parse]") {
    using enum bfjit::ir_token::token_type;
    {
        auto tokens = bfjit::parse("[][][]");
        CHECK_THAT(tokens, check_ir_tokens{{
            {0, right_paren},
            {0, left_paren},
            {0, right_paren},
            {0, left_paren},
            {0, right_paren},
            {0, left_paren},
        }});
    }
    {
        auto tokens = bfjit::parse("[+++-<>]");
        CHECK_THAT(tokens, check_ir_tokens{{
            {0, set_value, 0}
        }});
    }
}

TEST_CASE("nested loops", "[parse]") {
    using enum bfjit::ir_token::token_type;
    {
        auto tokens = bfjit::parse("[[]]");
        CHECK_THAT(tokens, check_ir_tokens{{
            {0, right_paren},
            {0, right_paren},
            {0, left_paren},
            {0, left_paren},
        }});
    }
    {
        auto tokens = bfjit::parse("[++[]]");
        CHECK_THAT(tokens, check_ir_tokens{{
            {0, right_paren},
            {0, add_value, 2},
            {0, right_paren},
            {0, left_paren},
            {0, left_paren},
        }});
    }
    {
        auto tokens = bfjit::parse("[++[--]<<<]");
        CHECK_THAT(tokens, check_ir_tokens{{
            {0, right_paren},
            {0, set_value, 0},
            {-3, move_ptr},
            {0, left_paren},
        }});
    }
    {
        auto tokens = bfjit::parse("[++[.[--]<<<],]");
        CHECK_THAT(tokens, check_ir_tokens{{
            {0, right_paren},
            {0, add_value, 2},
            {0, right_paren},
            {0, output},
            {0, set_value, 0},
            {-3, move_ptr},
            {0, left_paren},
            {0, input},
            {0, left_paren},
        }});
    }
}

TEST_CASE("optimized", "[parse]") {
    using enum bfjit::ir_token::token_type;

    CHECK_THAT(bfjit::parse("+++--"), check_ir_tokens{{
        {0, add_value, 1}
    }});
    CHECK_THAT(bfjit::parse("++-->."), check_ir_tokens{{
        {1, output}
    }});
    CHECK_THAT(bfjit::parse("++--++"), check_ir_tokens{{
        {0, add_value, 2}
    }});
    CHECK_THAT(bfjit::parse("+-+-+-+-+-+-+-+-+-+-+-+-+-+-+->."), check_ir_tokens{{
        {1, output}
    }});
    CHECK_THAT(bfjit::parse("++++------++++++++++"), check_ir_tokens{{
        {0, add_value, 8}
    }});
    CHECK_THAT(bfjit::parse("---++++------++++++++++"), check_ir_tokens{{
        {0, add_value, 5}
    }});
    CHECK_THAT(bfjit::parse("----+++-++>+++-"), check_ir_tokens{{
        {1, add_value, 2}
    }});
    CHECK_THAT(bfjit::parse("[-]"), check_ir_tokens{{
        {0, set_value, 0}
    }});
    CHECK_THAT(bfjit::parse("[-]+"), check_ir_tokens{{
        {0, set_value, 1}
    }});
    CHECK_THAT(bfjit::parse("[-]---"), check_ir_tokens{{
        {0, set_value, 253}
    }});
    CHECK_THAT(bfjit::parse("[-]---++"), check_ir_tokens{{
        {0, set_value, 255}
    }});
    CHECK_THAT(bfjit::parse("++++[-]--++"), check_ir_tokens{{
        {0, set_value, 0}
    }});
    CHECK_THAT(bfjit::parse("+[-]---++[+++]++++"), check_ir_tokens{{
        {0, set_value, 4}
    }});
    CHECK_THAT(bfjit::parse("++++,++"), check_ir_tokens{{
        {0, input},
        {0, add_value, 2},
    }});
    CHECK_THAT(bfjit::parse("[[-]+++]"), check_ir_tokens{{
        {0, set_value, 0},
    }});
    CHECK_THAT(bfjit::parse("[++]-----[[-]+++]"), check_ir_tokens{{
        {0, set_value, 0},
    }});
    CHECK_THAT(bfjit::parse("+++[>+>+++<<-]"), check_ir_tokens{{
        {0, add_value, 3},
        {0, mul_prolog},
        {1, mul_value, 1},
        {2, mul_value, 3},
        {0, set_value, 0},
    }});
    CHECK_THAT(bfjit::parse("+[>+<-]"), check_ir_tokens{{
        {0, add_value, 1},
        {0, mul_prolog},
        {1, mul_value, 1},
        {0, set_value, 0},
    }});
    CHECK_THAT(bfjit::parse("+[-+>+<-]"), check_ir_tokens{{
        {0, add_value, 1},
        {0, mul_prolog},
        {1, mul_value, 1},
        {0, set_value, 0},
    }});
    CHECK_THAT(bfjit::parse("+[-+>+<-]"), check_ir_tokens{{
        {0, add_value, 1},
        {0, mul_prolog},
        {1, mul_value, 1},
        {0, set_value, 0},
    }});
    CHECK_THAT(bfjit::parse("+[->>+<<]"), check_ir_tokens{{
        {0, add_value, 1},
        {0, mul_prolog},
        {2, mul_value, 1},
        {0, set_value, 0},
    }});
    CHECK_THAT(bfjit::parse("+[->--<+-]"), check_ir_tokens{{
        {0, add_value, 1},
        {0, mul_prolog},
        {1, mul_value, 254},
        {0, set_value, 0},
    }});
    CHECK_THAT(bfjit::parse("+++>+<[>+-<-]"), check_ir_tokens{{
        {0, add_value, 3},
        {1, add_value, 1},
        {0, set_value, 0},
    }});
    CHECK_THAT(bfjit::parse("+++>+<[>+-<>>+<<-]"), check_ir_tokens{{
        {0, add_value, 3},
        {1, add_value, 1},
        {0, mul_prolog},
        {2, mul_value, 1},
        {0, set_value, 0},
    }});
    CHECK_THAT(bfjit::parse("[-]+++[>+++++<-]>"), check_ir_tokens{{
        {0, set_value, 3},
        {0, mul_prolog},
        {1, mul_value, 5},
        {0, set_value, 0}
    }});
    CHECK_THAT(bfjit::parse(">+++[>>+++++>+<<<-]>"), check_ir_tokens{{
        {1, add_value, 3},
        {1, mul_prolog},
        {3, mul_value, 5},
        {4, mul_value, 1},
        {1, set_value, 0}
    }});
}

TEST_CASE("invalid", "[parsing]") {
    CHECK_THROWS_AS(bfjit::parse("["), bfjit::parse_error);
    CHECK_THROWS_AS(bfjit::parse("]"), bfjit::parse_error);

    CHECK_THROWS_AS(bfjit::parse("+++++[>+++++++>++<<-]>.>.["), bfjit::parse_error);
    CHECK_THROWS_AS(bfjit::parse("+++++[>+++++++>++<<-]>.>.]["), bfjit::parse_error);
}

TEST_CASE("general", "[executing]") {
    using snitch::matchers::check_bf_array_state;

    CHECK(exec_bf("+") == check_bf_array_state{{1}});
    CHECK(exec_bf("++++") == check_bf_array_state{{4}});
    CHECK(exec_bf("++--") == check_bf_array_state{{0}});
    CHECK(exec_bf("+++++++++++++++++++++++++") == check_bf_array_state{{25}});
    CHECK(exec_bf("-") == check_bf_array_state{{255}});
    CHECK(exec_bf("---") == check_bf_array_state{{253}});

    CHECK(exec_bf(std::string(255, '+')) == check_bf_array_state{{255}});
    CHECK(exec_bf(std::string(256, '+')) == check_bf_array_state{{0}});
    CHECK(exec_bf(std::string(257, '+')) == check_bf_array_state{{1}});
    CHECK(exec_bf(std::string(267, '+')) == check_bf_array_state{{11}});

    CHECK(exec_bf(std::string(255, '-')) == check_bf_array_state{{1}});
    CHECK(exec_bf(std::string(256, '-')) == check_bf_array_state{{0}});
    CHECK(exec_bf(std::string(257, '-')) == check_bf_array_state{{255}});
    CHECK(exec_bf(std::string(267, '-')) == check_bf_array_state{{245}});

    CHECK(exec_bf(std::string(200, '+') + std::string(200, '-')) == check_bf_array_state{{0}});
    CHECK(exec_bf(std::string(255, '+') + std::string(255, '-')) == check_bf_array_state{{0}});
    CHECK(exec_bf(std::string(256, '+') + std::string(256, '-')) == check_bf_array_state{{0}});
    CHECK(exec_bf(std::string(305, '+') + std::string(300, '-')) == check_bf_array_state{{5}});

    CHECK(exec_bf("+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+") == check_bf_array_state{{1}});

    CHECK(exec_bf("+++>+++++") == check_bf_array_state{{3, 5}});
    CHECK(exec_bf("+++>++++++<+") == check_bf_array_state{{4, 6}});
    CHECK(exec_bf("+>>++") == check_bf_array_state{{1, 0, 2}});
    CHECK(exec_bf("+>>++<+++") == check_bf_array_state{{1, 3, 2}});
    CHECK(exec_bf("+>+>+>+>+") == check_bf_array_state{{1, 1, 1, 1, 1}});
    CHECK(exec_bf("+>>++<+++>>>>++++++++") == check_bf_array_state{{1, 3, 2, 0, 0, 8}});
    CHECK(exec_bf("+>+<+>+<+>+<<<<>>><><><>><<<>>>>><<<<<") == check_bf_array_state{{3, 3, 0}});
    CHECK(exec_bf("++" + std::string(255, '>') + "+++" + std::string(254, '<') + "++++") == check_bf_array_state{{2, 4}});
    CHECK(exec_bf("++" + std::string(256, '>') + "+++" + std::string(254, '<') + "++++") == check_bf_array_state{{2, 0, 4}});
    CHECK(exec_bf("++" + std::string(257, '>') + "+++" + std::string(254, '<') + "++++") == check_bf_array_state{{2, 0, 0, 4}});
    CHECK(exec_bf("++" + std::string(128, '>') + "+++" + std::string(127, '<') + "++++") == check_bf_array_state{{2, 4, 0}});
    CHECK(exec_bf("++" + std::string(128, '>') + "+++" + std::string(128, '<') + "++++") == check_bf_array_state{{6, 0}});

    CHECK(exec_bf("[+]") == check_bf_array_state{{0}});
    CHECK(exec_bf("+[+]") == check_bf_array_state{{0}});
    CHECK(exec_bf("++[+]") == check_bf_array_state{{0}});
    CHECK(exec_bf("+++[-]") == check_bf_array_state{{0}});
    CHECK(exec_bf("++++++[-]") == check_bf_array_state{{0}});
    CHECK(exec_bf("++++++[--]") == check_bf_array_state{{0}});

    // mul_value
    CHECK(exec_bf("+++[>+<-]") == check_bf_array_state{{0, 3}});
    CHECK(exec_bf("+++[>++<-]") == check_bf_array_state{{0, 6}});
    CHECK(exec_bf("+++[>--<-]") == check_bf_array_state{{0, 250}});
    CHECK(exec_bf("----[>++<-]") == check_bf_array_state{{0, 248}});
    CHECK(exec_bf("+++[>+++<-]") == check_bf_array_state{{0, 9}});
    CHECK(exec_bf("+++[>++++<-]") == check_bf_array_state{{0, 12}});
    CHECK(exec_bf("+++[>+++++<-]") == check_bf_array_state{{0, 15}});
    CHECK(exec_bf("----[>+++++<-]") == check_bf_array_state{{0, 236}});
    CHECK(exec_bf("+++[>++++++<-]") == check_bf_array_state{{0, 18}});
    CHECK(exec_bf("+++[>+++++++<-]") == check_bf_array_state{{0, 21}});
    CHECK(exec_bf("-[>+++++++<-]") == check_bf_array_state{{0, 249}});
    CHECK(exec_bf("+++[>++++++++<-]") == check_bf_array_state{{0, 24}});
    CHECK(exec_bf("+++[>+++++++++<-]") == check_bf_array_state{{0, 27}});
    CHECK(exec_bf("+++[>++++++++++<-]") == check_bf_array_state{{0, 30}});
    CHECK(exec_bf("--[>++++++++++<-]") == check_bf_array_state{{0, 236}});
    CHECK(exec_bf("+++[>+++++++++++<-]") == check_bf_array_state{{0, 33}});
    CHECK(exec_bf("+++++++[>++++++++++++++++<-]") == check_bf_array_state{{0, 112}});
    CHECK(exec_bf("+++++++[>++++++++++++++++++++++++++++++++<-]") == check_bf_array_state{{0, 224}});
    CHECK(exec_bf("-------[>++++++++++++++++<-]") == check_bf_array_state{{0, 144}});
    CHECK(exec_bf("-------[>++++++++++++++++++++++++++++++++<-]") == check_bf_array_state{{0, 32}});
    CHECK(exec_bf("+++[>-<-]") == check_bf_array_state{{0, uint8_t(-3)}});
    CHECK(exec_bf("+++[>--<-]") == check_bf_array_state{{0, uint8_t(-6)}});
    CHECK(exec_bf("----[>--<-]") == check_bf_array_state{{0, 8}});
    CHECK(exec_bf("+++[>---<-]") == check_bf_array_state{{0, uint8_t(-9)}});
    CHECK(exec_bf("+++[>----<-]") == check_bf_array_state{{0, uint8_t(-12)}});
    CHECK(exec_bf("+++[>-----<-]") == check_bf_array_state{{0, uint8_t(-15)}});
    CHECK(exec_bf("----[>-----<-]") == check_bf_array_state{{0, 20}});
    CHECK(exec_bf("+++[>------<-]") == check_bf_array_state{{0, uint8_t(-18)}});
    CHECK(exec_bf("+++[>-------<-]") == check_bf_array_state{{0, uint8_t(-21)}});
    CHECK(exec_bf("-[>-------<-]") == check_bf_array_state{{0, 7}});
    CHECK(exec_bf("+++[>--------<-]") == check_bf_array_state{{0, uint8_t(-24)}});
    CHECK(exec_bf("+++[>---------<-]") == check_bf_array_state{{0, uint8_t(-27)}});
    CHECK(exec_bf("+++[>----------<-]") == check_bf_array_state{{0, uint8_t(-30)}});
    CHECK(exec_bf("--[>----------<-]") == check_bf_array_state{{0, 20}});
    CHECK(exec_bf("+++[>-----------<-]") == check_bf_array_state{{0, uint8_t(-33)}});
    CHECK(exec_bf("+++++++[>----------------<-]") == check_bf_array_state{{0, 144}});
    CHECK(exec_bf("+++++++[>--------------------------------<-]") == check_bf_array_state{{0, 32}});
    CHECK(exec_bf("-------[>----------------<-]") == check_bf_array_state{{0, 112}});
    CHECK(exec_bf("-------[>--------------------------------<-]") == check_bf_array_state{{0, 224}});
    CHECK(exec_bf("-[>+++<-]") == check_bf_array_state{{0, 253}});
    CHECK(exec_bf("++>+<[>+-<-]") == check_bf_array_state{{0, 1}});
    CHECK(exec_bf("+[->--<+-]") == check_bf_array_state{{0, 254}});
    CHECK(exec_bf("++[->--<+-]") == check_bf_array_state{{0, 252}});
    CHECK(exec_bf("+++[->--<+-]") == check_bf_array_state{{0, 250}});
    CHECK(exec_bf("++++[>++<-]") == check_bf_array_state{{0, 8}});
    CHECK(exec_bf("++++[>+>+<<-]") == check_bf_array_state{{0, 4, 4}});
    CHECK(exec_bf("++++[>+>++<<-]") == check_bf_array_state{{0, 4, 8}});
    CHECK(exec_bf("+++>++<[>+++<-]") == check_bf_array_state{{0, 11}});
    CHECK(exec_bf("++++>++<[>---<>>+<<-]") == check_bf_array_state{{0, 246, 4}});
    CHECK(exec_bf("+++++>++<>>----<<[>---<>>+<<><<>>>>++++++<<<-]+++") == check_bf_array_state{{3, 243, 1, 30}});

    CHECK(exec_bf(">+<++++[-]") == check_bf_array_state{{0, 1}});
    CHECK(exec_bf("+>+>+>+>+<<<<[>]+++") == check_bf_array_state{{1, 1, 1, 1, 1, 3}});

    CHECK(exec_bf("++[>+[>+<-]<-]") == check_bf_array_state{{0, 0, 2}});
    CHECK(exec_bf("++>+++<[>[>+>+<<-]>[<+>-]<<-]") == check_bf_array_state{{0, 3, 0, 6, 0}});

    CHECK(exec_bf(">[-]<") == check_bf_array_state{{0, 0}});
    CHECK(exec_bf(">[+]<") == check_bf_array_state{{0, 0}});
    CHECK(exec_bf(">+++<[>[.]]") == check_bf_array_state{{0, 3}});

    // set cell0 to 0
    CHECK(exec_bf("-[-]") == check_bf_array_state{{0}});
    CHECK(exec_bf("--[-]") == check_bf_array_state{{0}});
    CHECK(exec_bf("++++[-]") == check_bf_array_state{{0}});
    CHECK(exec_bf("++++++++++[-]") == check_bf_array_state{{0}});
    CHECK(exec_bf("+++[+]") == check_bf_array_state{{0}});
    CHECK(exec_bf("++++++[+]") == check_bf_array_state{{0}});
    CHECK(exec_bf("-[+]") == check_bf_array_state{{0}});
    CHECK(exec_bf("---[+]") == check_bf_array_state{{0}});

    // set cell0 to n
    CHECK(exec_bf("-[-]++") == check_bf_array_state{{2}});
    CHECK(exec_bf("--[-]++++") == check_bf_array_state{{4}});
    CHECK(exec_bf("++++[-]------") == check_bf_array_state{{250}});

    CHECK(exec_bf("+>+>+<<[->>[->+>+<<]<[->>+<<]>>[-<+>]>[-<<<+>>>]<<<<]>>") == check_bf_array_state{{0, 1, 2}});
    CHECK(exec_bf("++>+>+<<[->>[->+>+<<]<[->>+<<]>>[-<+>]>[-<<<+>>>]<<<<]>>") == check_bf_array_state{{0, 2, 3}});
    CHECK(exec_bf("+++>+>+<<[->>[->+>+<<]<[->>+<<]>>[-<+>]>[-<<<+>>>]<<<<]>>") == check_bf_array_state{{0, 3, 5}});

    // https://www.reddit.com/r/brainfuck/comments/f25ddg/comment/fhe9l42
    CHECK(exec_bf(">+[[<+>>+>+<<-]>]") == check_bf_array_state{{1, 1, 2, 3, 5, 8, 13, 21, 34, 55, 89, 144, 233}});

    // moves the value of the current cell (cell0) two cells to the right (cell2)
    CHECK(exec_bf("+++++>>[-]<<[->>+<<]") == check_bf_array_state{{0, 0, 5}});
    // moves the value of the current cell (cell0) two cells to the right (cell3)
    CHECK(exec_bf("+++++++>>>[-]<<<[->>>+<<<]") == check_bf_array_state{{0, 0, 0, 7}});

    // https://esolangs.org/wiki/Brainfuck_constants
    CHECK(exec_bf("") == check_bf_array_state{{0}});
    CHECK(exec_bf("+") == check_bf_array_state{{1}});
    CHECK(exec_bf("++") == check_bf_array_state{{2}});
    CHECK(exec_bf("+++") == check_bf_array_state{{3}});
    CHECK(exec_bf("++++") == check_bf_array_state{{4}});
    CHECK(exec_bf("+++++") == check_bf_array_state{{5}});
    CHECK(exec_bf("++++++") == check_bf_array_state{{6}});
    CHECK(exec_bf("+++[>+++++<-]>") == check_bf_array_state{{0, 15, 0}});
    CHECK(exec_bf("++++[>++++<-]>") == check_bf_array_state{{0, 16, 0}});
    CHECK(exec_bf(">+[>-[-<]>>]>") == check_bf_array_state{{0, 0, 0, 0, 0, 2, 0, 16}});
    CHECK(exec_bf("++++[>++++<-]>+") == check_bf_array_state{{0, 17, 0}});
    CHECK(exec_bf(">+[>-[-<]>>]>+") == check_bf_array_state{{0, 0, 0, 0, 0, 2, 0, 17}});
    CHECK(exec_bf("+++[>++++++<-]>") == check_bf_array_state{{0, 18}});
    CHECK(exec_bf("+++[>++++++<-]>+") == check_bf_array_state{{0, 19}});
    CHECK(exec_bf("++++[>+++++<-]>") == check_bf_array_state{{0, 20}});
    CHECK(exec_bf("+++[>+++++++<-]>") == check_bf_array_state{{0, 21}});
    CHECK(exec_bf("-[+[-<]>>++++]<") == check_bf_array_state{{0, 0, 0, 0, 21}});
    CHECK(exec_bf("+++[>+++++++<-]>+") == check_bf_array_state{{0, 22}});
    CHECK(exec_bf(">++[++[<]>->+]<") == check_bf_array_state{{0, 0, 0, 0, 22}});
    CHECK(exec_bf("++++[>++++++<-]>-") == check_bf_array_state{{0, 23}});
    CHECK(exec_bf(">-[++++[<]>->+]<") == check_bf_array_state{{0, 0, 0, 23}});
    CHECK(exec_bf("++++[>++++++<-]>") == check_bf_array_state{{0, 24}});
    CHECK(exec_bf("+++++[>+++++<-]>") == check_bf_array_state{{0, 25}});
    CHECK(exec_bf("+++++[>+++++<-]>+") == check_bf_array_state{{0, 26}});
    CHECK(exec_bf(">++[[+<]>+>++]<-") == check_bf_array_state{{0, 0, 0, 26}});
    CHECK(exec_bf("+++++++++[>+++++++++++++<-]>") == check_bf_array_state{{0, 117}});
    CHECK(exec_bf("++++[>++++<-]>+[<+++++++>-]<") == check_bf_array_state{{119, 0}});
    CHECK(exec_bf("++++[>++++<-]>[<++++++++>-]<-") == check_bf_array_state{{127, 0}});
    CHECK(exec_bf("--[>-<--]>++++") == check_bf_array_state{{0, 133, 0}});
    CHECK(exec_bf("++++++[>++++++<-]>+[<++++>-]<") == check_bf_array_state{{148, 0}});
    CHECK(exec_bf(">->+[->+++++[-<+++++>]<<]>") == check_bf_array_state{{0, 148, 0}});
    CHECK(exec_bf("+++++[>+++++<-]>+[<++++++>-]<") == check_bf_array_state{{156, 0}});
    CHECK(exec_bf("-[>--<-----]>++") == check_bf_array_state{{0, 156}});
    CHECK(exec_bf("+++++[>++++++++++<-]>+[<+++++>-]<") == check_bf_array_state{{255, 0}});
    CHECK(exec_bf("++++[->[->++<]>+[-<++>]<+<]>") == check_bf_array_state{{0, 255}});
    CHECK(exec_bf("-") == check_bf_array_state{{255}});

    // factorial (https://www.reddit.com/r/brainfuck/comments/2yiipm/a_factorial_function)
    CHECK(exec_bf("+[->+<]>[[>+>+<<-]>>-<[-<+>]>[-<+>]<]<[->+<]<[[->>[-<+>>+<]>[-<+>]<<<]>>[-]<<<]>>[-<<+>>]<<") == check_bf_array_state{{1}}); // 1!
    CHECK(exec_bf("++[->+<]>[[>+>+<<-]>>-<[-<+>]>[-<+>]<]<[->+<]<[[->>[-<+>>+<]>[-<+>]<<<]>>[-]<<<]>>[-<<+>>]<<") == check_bf_array_state{{2}}); // 2!
    CHECK(exec_bf("+++[->+<]>[[>+>+<<-]>>-<[-<+>]>[-<+>]<]<[->+<]<[[->>[-<+>>+<]>[-<+>]<<<]>>[-]<<<]>>[-<<+>>]<<") == check_bf_array_state{{6}}); // 3!
    CHECK(exec_bf("++++[->+<]>[[>+>+<<-]>>-<[-<+>]>[-<+>]<]<[->+<]<[[->>[-<+>>+<]>[-<+>]<<<]>>[-]<<<]>>[-<<+>>]<<") == check_bf_array_state{{24}}); // 4!
    CHECK(exec_bf("+++++[->+<]>[[>+>+<<-]>>-<[-<+>]>[-<+>]<]<[->+<]<[[->>[-<+>>+<]>[-<+>]<<<]>>[-]<<<]>>[-<<+>>]<<") == check_bf_array_state{{120}}); // 5!
    CHECK(exec_bf("++++++[->+<]>[[>+>+<<-]>>-<[-<+>]>[-<+>]<]<[->+<]<[[->>[-<+>>+<]>[-<+>]<<<]>>[-]<<<]>>[-<<+>>]<<") == check_bf_array_state{{208}}); // 6!
    CHECK(exec_bf("+++++++[->+<]>[[>+>+<<-]>>-<[-<+>]>[-<+>]<]<[->+<]<[[->>[-<+>>+<]>[-<+>]<<<]>>[-]<<<]>>[-<<+>>]<<") == check_bf_array_state{{176}}); // 7!
    CHECK(exec_bf("++++++++[->+<]>[[>+>+<<-]>>-<[-<+>]>[-<+>]<]<[->+<]<[[->>[-<+>>+<]>[-<+>]<<<]>>[-]<<<]>>[-<<+>>]<<") == check_bf_array_state{{128}}); // 8!
    CHECK(exec_bf("+++++++++[->+<]>[[>+>+<<-]>>-<[-<+>]>[-<+>]<]<[->+<]<[[->>[-<+>>+<]>[-<+>]<<<]>>[-]<<<]>>[-<<+>>]<<") == check_bf_array_state{{128}}); // 9!
    CHECK(exec_bf("++++++++++[->+<]>[[>+>+<<-]>>-<[-<+>]>[-<+>]<]<[->+<]<[[->>[-<+>>+<]>[-<+>]<<<]>>[-]<<<]>>[-<<+>>]<<") == check_bf_array_state{{0}}); // 10!

    // swap
    CHECK(exec_bf(">++++>--<[<+>-]>[<+>-]<<[>>+<<-]") == check_bf_array_state{{0, 254, 4}});
    CHECK(exec_bf(">+++>++<[<+>-]>[<+>-]<<[>>+<<-]") == check_bf_array_state{{0, 2, 3}});

    // -x
    CHECK(exec_bf(">+++++[<->-]<[>-<+]") == check_bf_array_state{{0, 251}});

    // termial
    CHECK(exec_bf("+[>+<-]>[[>+>+<<-]>>[-<<+>>]<-]<[[>[<+>-]]<<]>[<+>-]") == check_bf_array_state{{1}});
    CHECK(exec_bf("++[>+<-]>[[>+>+<<-]>>[-<<+>>]<-]<[[>[<+>-]]<<]>[<+>-]") == check_bf_array_state{{3}});
    CHECK(exec_bf("+++[>+<-]>[[>+>+<<-]>>[-<<+>>]<-]<[[>[<+>-]]<<]>[<+>-]") == check_bf_array_state{{6}});
    CHECK(exec_bf("++++[>+<-]>[[>+>+<<-]>>[-<<+>>]<-]<[[>[<+>-]]<<]>[<+>-]") == check_bf_array_state{{10}});
    CHECK(exec_bf("+++++[>+<-]>[[>+>+<<-]>>[-<<+>>]<-]<[[>[<+>-]]<<]>[<+>-]") == check_bf_array_state{{15}});
    CHECK(exec_bf("++++++[>+<-]>[[>+>+<<-]>>[-<<+>>]<-]<[[>[<+>-]]<<]>[<+>-]") == check_bf_array_state{{21}});
    CHECK(exec_bf("+++++++[>+<-]>[[>+>+<<-]>>[-<<+>>]<-]<[[>[<+>-]]<<]>[<+>-]") == check_bf_array_state{{28}});

    // move pointer x cells to the right
    CHECK(exec_bf("+++>++[-[+>]+[<]>-]>[[-]>]-<+") == check_bf_array_state{{0, 0, 0, 1, 255, 0}});
    CHECK(exec_bf("+++++>++[-[+>]+[<]>-]>[[-]>]-") == check_bf_array_state{{0, 0, 0, 0, 0, 0, 255}});
    // move pointer x cells to the left
    CHECK(exec_bf(">>>>>++<++[-[+<]+[>]<-]<[[-]<]+++") == check_bf_array_state{{0, 0, 3, 0, 0, 0}});
    CHECK(exec_bf(">>>>>+++<++[-[+<]+[>]<-]<[[-]<]---") == check_bf_array_state{{0, 253, 0, 0, 0, 0}});
    CHECK(exec_bf(">>>>>++++<++[-[+<]+[>]<-]<[[-]<]------") == check_bf_array_state{{250, 0, 0, 0, 0, 0}});

    // ==
    CHECK(exec_bf("+++>+++<[->-<]+>[<->[-]]") == check_bf_array_state{{1}});
    CHECK(exec_bf("+++>++++<[->-<]+>[<->[-]]") == check_bf_array_state{{0}});
    CHECK(exec_bf("+++>-<[->-<]+>[<->[-]]") == check_bf_array_state{{0}});
    CHECK(exec_bf("-->--<[->-<]+>[<->[-]]") == check_bf_array_state{{1}});

    // logical not
    CHECK(exec_bf("+->+<[>+<[-]]>[<+>-]<-") == check_bf_array_state{{0}});
    CHECK(exec_bf("->+<[>+<[-]]>[<+>-]<-") == check_bf_array_state{{1}});
    CHECK(exec_bf("+-->+<[>+<[-]]>[<+>-]<-") == check_bf_array_state{{1}});
    CHECK(exec_bf("-+->+<[>+<[-]]>[<+>-]<-") == check_bf_array_state{{1}});

    // multiply by constant
    CHECK(exec_bf("+++[>++<-]") == check_bf_array_state{{0, 6}});
    CHECK(exec_bf("+++[>+++<-]") == check_bf_array_state{{0, 9}});
    CHECK(exec_bf("++++[>+++>++<<-]") == check_bf_array_state{{0, 12, 8}});
    CHECK(exec_bf("+[>+++>++<<-]") == check_bf_array_state{{0, 3, 2}});
    CHECK(exec_bf("[>+++>++<<-]") == check_bf_array_state{{0, 0, 0}});
    CHECK(exec_bf("-[>+>++>+++<<<-]") == check_bf_array_state{{0, 255, 254, 253}});
    CHECK(exec_bf("-[>->+>+-<<<-]") == check_bf_array_state{{0, 1, 255, 0}});

    // x^2
    CHECK(exec_bf("[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{0}});
    CHECK(exec_bf("+[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{1}});
    CHECK(exec_bf("++[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{4}});
    CHECK(exec_bf("+++[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{9}});
    CHECK(exec_bf("++++[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{16}});
    CHECK(exec_bf("+++++[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{25}});
    CHECK(exec_bf("++++++[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{36}});
    CHECK(exec_bf("+++++++[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{49}});
    CHECK(exec_bf("++++++++[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{64}});
    CHECK(exec_bf("+++++++++[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{81}});
    CHECK(exec_bf("++++++++++[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{100}});
    CHECK(exec_bf("-[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{1}});
    CHECK(exec_bf("--[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{4}});
    CHECK(exec_bf("---[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{9}});
    CHECK(exec_bf("----[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{16}});
    CHECK(exec_bf("-----[>+<-]>[-[>+<<++>-]<+>>[<+>-]<]") == check_bf_array_state{{25}});

    // x - y
    CHECK(exec_bf("+++++>++[<->>+<-]>[<+>-]") == check_bf_array_state{{3, 2, 0}});
    CHECK(exec_bf("+>+++[<->>+<-]>[<+>-]") == check_bf_array_state{{254, 3, 0}});
    CHECK(exec_bf("+>+[<->>+<-]>[<+>-]") == check_bf_array_state{{0, 1, 0}});
    CHECK(exec_bf(">[<->>+<-]>[<+>-]") == check_bf_array_state{{0, 0, 0}});
    CHECK(exec_bf("++>--[<->>+<-]>[<+>-]") == check_bf_array_state{{4, 254, 0}});
    CHECK(exec_bf("-->---[<->>+<-]>[<+>-]") == check_bf_array_state{{1, 253, 0}});

    // not x (bitwise)
    CHECK(exec_bf("+++-[>-<-]>[<+>-]") == check_bf_array_state{{254, 0}});
    CHECK(exec_bf("-[>-<-]>[<+>-]") == check_bf_array_state{{1, 0}});
    CHECK(exec_bf("---[>-<-]>[<+>-]") == check_bf_array_state{{3, 0}});

    // x * y
    CHECK(exec_bf("+++>++<[>>>+<<<-]>>>[<<[<+>>+<-]>[<+>-]>-]") == check_bf_array_state{{6, 2, 0, 0}});
    CHECK(exec_bf("+++>++++<[>>>+<<<-]>>>[<<[<+>>+<-]>[<+>-]>-]") == check_bf_array_state{{12, 4, 0, 0}});
    CHECK(exec_bf("++>-<[>>>+<<<-]>>>[<<[<+>>+<-]>[<+>-]>-]") == check_bf_array_state{{254, 255, 0, 0}});
    CHECK(exec_bf("+++++>--<[>>>+<<<-]>>>[<<[<+>>+<-]>[<+>-]>-]") == check_bf_array_state{{246, 254, 0, 0}});
    CHECK(exec_bf("---->--<[>>>+<<<-]>>>[<<[<+>>+<-]>[<+>-]>-]") == check_bf_array_state{{8, 254, 0, 0}});
    CHECK(exec_bf("----->+++++<[>>>+<<<-]>>>[<<[<+>>+<-]>[<+>-]>-]") == check_bf_array_state{{231, 5, 0, 0}});
    CHECK(exec_bf(">++++<[>>>+<<<-]>>>[<<[<+>>+<-]>[<+>-]>-]") == check_bf_array_state{{0, 4, 0, 0}});
    CHECK(exec_bf("+++++++++><[>>>+<<<-]>>>[<<[<+>>+<-]>[<+>-]>-]") == check_bf_array_state{{0, 0, 0, 0}});
    CHECK(exec_bf(">--------------<[>>>+<<<-]>>>[<<[<+>>+<-]>[<+>-]>-]") == check_bf_array_state{{0, 242, 0, 0}});
    CHECK(exec_bf("-----><[>>>+<<<-]>>>[<<[<+>>+<-]>[<+>-]>-]") == check_bf_array_state{{0, 0, 0, 0}});
}

TEST_CASE("io", "[executing]") {
    CHECK(io_exec_bf("", "++++++++[>++++[>++>+++>+++>+<<<<-]>+>+>->>+[<]<-]>>.>---.+++++++..+++.>>.<-.<.+++.------.--------.>>+.>++.") ==
        "Hello World!\n"
    );
    CHECK(io_exec_bf("", "+++++++++++[>++++++>+++++++++>++++++++>++++>+++>+<<<<<<-]>++++++.>++.+++++++..+++.>>.>-.<<-.<.+++.------.--------.>>>+.>-.") ==
        "Hello, World!\n"
    );
    CHECK(io_exec_bf("", "+[>>>->-[>->----<<<]>>]>.---.>+..+++.>>.<.>>---.<<<.+++.------.<-.>>+.") ==
        "hello, world!"
    );
    CHECK(io_exec_bf("", "+[-->-[>>+>-----<<]<--<---]>-.>>>+.>>..+++[.>]<<<<.+++.------.<<-.>>>>+.") ==
        "Hello, World!"
    );
    // https://esolangs.org/wiki/Brainfuck#Cell_size
    CHECK(io_exec_bf("", "++++++++[>++++++++<-]>[<++++>-]+<[>-<[>++++<-]>[<++++++++>-]<[>++++++++<-]+>[>++++++++++[>+++++<-]>+.-.[-]<<[-]<->] <[>>+++++++[>+++++++<-]>.+++++.[-]<<<-]] >[>++++++++[>+++++++<-]>.[-]<<-]<+++++++++++[>+++>+++++++++>+++++++++>+<<<<-]>-.>-.+++++++.+++++++++++.<.>>.++.+++++++..<-.>>-.[[-]<]") ==
        "8 bit cells\n"
    );
    // https://copy.sh/brainfuck/prog/quine505.b
    const char quine505_b_program[] = "-->+++>+>+>+>+++++>++>++>->+++>++>+>>>>>>>>>>>>>>>>->++++>>>>->+++>+++>+++>+++>+++>+++>+>+>>>->->>++++>+>>>>->>++++>+>+>>->->++>++>++>++++>+>++>->++>++++>+>+>++>++>->->++>++>++++>+>+>>>>>->>->>++++>++>++>++++>>>>>->>>>>+++>->++++>->->->+++>>>+>+>+++>+>++++>>+++>->>>>>->>>++++>++>++>+>+++>->++++>>->->+++>+>+++>+>++++>>>+++>->++++>>->->++>++++>++>++++>>++[-[->>+[>]++[<]<]>>+[>]<--[++>++++>]+[<]<<++]>>>[>]++++>++++[--[+>+>++++<<[-->>--<<[->-<[--->>+<<[+>+++<[+>>++<<]]]]]]>+++[>+++++++++++++++<-]>--.<<<]";
    CHECK(io_exec_bf("", quine505_b_program) == quine505_b_program);

    // https://brainfuck.org/400quine.b
    const char quine400_b_program[] = "->++>+++>+>+>+++>>>>>>>>>>>>>>>>>>>>>>+>+>++>+++>++>>+++>+>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>+>+>>+++>>>>+++>>>+++>+>>>>>>>++>+++>+++>+>+++>+>>+++>>>+++>+>++>+++>>>+>+>+>+>++>+++>+>+>>+++>>>>>>>+>+>>>+>+>++>+++>+++>+>>+++>+++>+>+++>+>++>+++>++>>+>+>++>+++>+>+>>+++>>>+++>+>>>++>+++>+++>+>>+++>>>+++>+>+++>+>>+++>>+++>>+[[>>+[>]+>+[<]<-]>>[>]<+<+++[<]<<+]>+[>>]+++>+[+[<++++++++++++++++>-]<++++++++++.<]";
    CHECK(io_exec_bf("", quine400_b_program) == quine400_b_program);

    CHECK(io_exec_bf("", "+[[->]-[-<]>-]>.>>>>.<<<<-.>>-.>.<<.>>>>-.<<<<<++.>>++.") ==
        "brainfuck"
    );
    // https://brainfuck.org/rot13.b
    const char rot32_b_program[] = ",[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>++++++++++++++<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>>+++++[<----->-]<<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>++++++++++++++<-[>+<-[>+<-[>+<-[>+<-[>+<-[>++++++++++++++<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>>+++++[<----->-]<<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>+<-[>++++++++++++++<-[>+<-]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]>.[-]<,]";
    CHECK(io_exec_bf("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~", rot32_b_program) ==
        "nopqrstuvwxyzabcdefghijklmNOPQRSTUVWXYZABCDEFGHIJKLM0123456789!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~"
    );
    CHECK(io_exec_bf("~mlk zyx", rot32_b_program) == "~zyx mlk");
    // https://brainfuck.org/jabh.b
    CHECK(io_exec_bf("", "+++[>+++++<-]>[>+>+++>+>++>+++++>++<[++<]>---]>->-.[>++>+<<--]>--.--.+.>>>++.<<.<------.+.+++++.>>-.<++++.<--.>>>.<<---.<.-->-.>+.[+++++.---<]>>[.--->]<<.<+.++.++>+++[.<]")
        == "Just another brainfuck hacker"
    );
    // https://brainfuck.org/short.b
    CHECK(io_exec_bf("abcdef", ",[.[-],]") == "abcdef");
    CHECK(io_exec_bf("123456", ">,[>,]<[.<]") == "654321");
    CHECK(io_exec_bf("aaa\nbbb\tccc\n\tddd\t\teee\n\n\n\tfff", ",[---------[-[++++++++++.[-]]],]") == "aaabbbcccdddeeefff");
    CHECK(io_exec_bf("\x05#\n", "++++[>++++++++<-],[[>+.-<-]>.<,]") == "!!!!! !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!! !!!!!!!!!! ");
    CHECK(io_exec_bf("", "++++++++++[>++++++++++>+<<-]>[>.<-]") == std::string(100, '\n'));
    CHECK(io_exec_bf("#!", "+++++[>+++++++++<-],[[>--.++>+<<-]>+.->[<.>-]<<,]") == "+++++++++++++++++++++++++++++++++++.-----------------------------------+++++++++++++++++++++++++++++++++.---------------------------------");
    CHECK(io_exec_bf("swr68aqh9efsyd05jt3433!", ">>,[>>,]<<[[-<+<]>[>[>>]<[.[-]<[[>>+<<-]<]>>]>]<<]") == "!033345689adefhjqrsstwy");
    CHECK(io_exec_bf("01001000011001010110110001101100011011110010110000100000010101110110111101110010011011000110010000100001", ">,[>>>++++++++[<[<++>-]<+[>+<-]<-[-[-<]>]>[-<]<,>>>-]<.[-]<<]") == "Hello, World!");
    CHECK(io_exec_bf("", ">++++[>++++++<-]>-[[<+++++>>+<-]>-]<<[<]>>>>--.<<<-.>>>-.<.<.>---.<<+++.>>>++.<<---.[>]<<.") == "brainfuck\n");
    CHECK(io_exec_bf("", "++++++++[>++++[>++>+++>+++>+<<<<-]>+>->+>>+[<]<-]>>.>>---.+++++++..+++.>.<<-.>.+++.------.--------.>+.>++.") == "Hello World!\n");

    // https://brainfuck.org/squares.b
    CHECK(io_exec_bf("", "++++[>+++++<-]>[<+++++>-]+<+[>[>+>+<<-]++>>[<<+>>-]>>>[-]++>[-]+>>>+[[-]++++++>>>]<<<[[<++++++++<++>>-]+<.<[>----<-]<]<<[>>>>>[>>>[-]+++++++++<[>-<-]+++++++++>[-[<->-]+[<<<]]<[>+<-]>]<<-]<<-]")
        == "0\n1\n4\n9\n16\n25\n36\n49\n64\n81\n100\n121\n144\n169\n196\n225\n256\n289\n324\n361\n400\n441\n484\n529\n576\n625\n676\n729\n784\n841\n900\n961\n1024\n1089\n1156\n1225\n1296\n1369\n1444\n1521\n1600\n1681\n1764\n1849\n1936\n2025\n2116\n2209\n2304\n2401\n2500\n2601\n2704\n2809\n2916\n3025\n3136\n3249\n3364\n3481\n3600\n3721\n3844\n3969\n4096\n4225\n4356\n4489\n4624\n4761\n4900\n5041\n5184\n5329\n5476\n5625\n5776\n5929\n6084\n6241\n6400\n6561\n6724\n6889\n7056\n7225\n7396\n7569\n7744\n7921\n8100\n8281\n8464\n8649\n8836\n9025\n9216\n9409\n9604\n9801\n10000\n"
    );
    // https://brainfuck.org/tests.b
    CHECK(io_exec_bf("", R"([]++++++++++[>>+>+>++++++[<<+<+++>>>-]<<<<-]\"A*$";?@![#>>+<<]>[>>]<<<<[>++<[-]]>.>.)")
        == "H\n"
    );
    // https://brainfuck.org/qsort.b
    const char qsort_b_program[] = ">>+>>>>>,[>+>>,]>+[--[+<<<-]<[<+>-]<[<[->[<<<+>>>>+<-]<<[>>+>[->]<<[<]<-]>]>>>+<[[-]<[>+<-]<]>[[>>>]+<<<-<[<<[<<<]>>+>[>>>]<-]<<[<<<]>[>>[>>>]<+<<[<<<]>-]]+<<<]+[->>>]>>]>>[.>>>]";
    CHECK(io_exec_bf("\x7fzyxwvutsrqponmlkjihgfedcbaZYXWVUTSRQPONMLKJIHGFEDCBA9876543210!@#$%^&*()_+-=[]{}\\|;:\'\",.<>/? aaabbbcccdddeeefffggghhhiiijjjkkklllmmmnnnooopppqqqrrrssstttuuuvvvwwwxxxyyyzzzAAAABBBBCCCCDDDDEEEEFFFFGGGGHHHHIIIJJJKKKLLLMMMNNNOOOPPPQQQRRRSSSTTTUUUVVVWWWXXXYYYZZZ\x7f\x00", qsort_b_program)
        == " !\"#$%&\'()*+,-./0123456789:;<=>?@AAAAABBBBBCCCCCDDDDDEEEEEFFFFFGGGGGHHHHHIIIIJJJJKKKKLLLLMMMMNNNNOOOOPPPPQQQQRRRRSSSSTTTTUUUUVVVVWWWWXXXXYYYYZZZZ[\\]^_aaaabbbbccccddddeeeeffffgggghhhhiiiijjjjkkkkllllmmmmnnnnooooppppqqqqrrrrssssttttuuuuvvvvwwwwxxxxyyyyzzzz{|}\x7f\x7f"
    );
    // https://brainfuck.org/isort.b
    const char isort_b_program[] = ">+[<[[>>+<<-]>[<<+<[->>+[<]]>>>[>]<<-]<<<]>>[<<+>>-]<[>+<-]>[>>]<,]<<<[<+<]>[>.>]";
    CHECK(io_exec_bf("\x7fzyxwvutsrqponmlkjihgfedcbaZYXWVUTSRQPONMLKJIHGFEDCBA9876543210!@#$%^&*()_+-=[]{}\\|;:\'\",.<>/? aaabbbcccdddeeefffggghhhiiijjjkkklllmmmnnnooopppqqqrrrssstttuuuvvvwwwxxxyyyzzzAAAABBBBCCCCDDDDEEEEFFFFGGGGHHHHIIIJJJKKKLLLMMMNNNOOOPPPQQQRRRSSSTTTUUUVVVWWWXXXYYYZZZ\x7f\x00", isort_b_program)
        == " !\"#$%&\'()*+,-./0123456789:;<=>?@AAAAABBBBBCCCCCDDDDDEEEEEFFFFFGGGGGHHHHHIIIIJJJJKKKKLLLLMMMMNNNNOOOOPPPPQQQQRRRRSSSSTTTTUUUUVVVVWWWWXXXXYYYYZZZZ[\\]^_aaaabbbbccccddddeeeeffffgggghhhhiiiijjjjkkkkllllmmmmnnnnooooppppqqqqrrrrssssttttuuuuvvvvwwwwxxxxyyyyzzzz{|}\x7f\x7f"
    );
    // https://brainfuck.org/utm.b
    const char utm_b_program[] = "+++>++>>>+[>>,[>+++++<[[->]<<]<[>]>]>-[<<+++++>>-[<<---->>-[->]<]]<[<-<[<]+<+[>]<<+>->>>]<]<[<]>[-[>++++++<-]>[<+>-]+<<<+++>+>[-[<<+>->-[<<[-]>>-[<<++>+>-[<<-->->>+++<-[<<+>+>>--<-[<<->->-[<<++++>+>>+<-[>-<-[<<->->-[<<->>-[<<+++>>>-<-[<<---->>>++<-[<<++>>>+<-[>[-]<-[<<->>>+++<-[<<->>>--<-[<<++++>+>>+<-[<<[-]>->>++<-[<<+++++>+>>--<-[<->>++<[<<->>-]]]]]]]]]]]]]]]]]]]]]]<[->>[<<+>>-]<<<[>>>+<<<-]<[>>>+<<<-]]>>]>[-[---[-<]]>]>[+++[<+++++>--]>]+<++[[>+++++<-]<]>>[-.>]";
    CHECK(io_exec_bf("b1b1bbb1c1c11111d", utm_b_program) == "1c11111\n");

    // https://brainfuck.org/wc.b
    const char wc_b_program[] = ">>>+>>>>>+>>+>>+[<<],[-[-[-[-[-[-[-[-[<+>-[>+<-[>-<-[-[-[<++[<++++++>-]<[>>[-<]<[>]<-]>>[<+>-[<->[-]]]]]]]]]]]]]]]]<[-<<[-]+>]<<[>>>>>>+<<<<<<-]>[>]>>>>>>>+>[<+[>+++++++++<-[>-<-]++>[<+++++++>-[<->-]+[+>>>>>>]]<[>+<-]>[>>>>>++>[-]]+<]>[-<<<<<<]>>>>],]+<++>>>[[+++++>>>>>>]<+>+[[<++++++++>-]<.<<<<<]>>>>>>>>]";
    CHECK(io_exec_bf("Lorem ipsum dolor sit amet, consectetur adipiscing elit.\nFusce elementum, diam vitae fermentum feugiat, libero mauris eleifend ex, non ullamcorper diam nunc sed arcu.\nIn eu enim malesuada, blandit sapien vitae, semper magna.\nSed vitae lectus nec urna tincidunt ullamcorper. Nunc auctor orci vel ex semper, non lacinia sapien aliquet. Fusce finibus, purus a blandit dapibus, tellus quam maximus ipsum, id luctus ipsum nunc et sem. Quisque feugiat luctus massa in interdum. Vivamus sollicitudin mollis ex ac pulvinar. Pellentesque vestibulum in mi tempus cursus.", wc_b_program)
        == "\t3\t84\t560\n");

    // https://www.reddit.com/r/brainfuck/comments/1pu9ht5/compute_the_max_of_two_arbitrary_integers_given
    const char max_program[] = ">>>+[>,<+[->-----<]>[--<++++++[->------<]>>>[>>>]+[<<[->>>+<<<]<]+>]<]>+[+>,<[->-----<]>[--<++++++[->------<]>>[>>>]+[<[->>>+<<<]<<]>+>]<]>>[>>>]<<<[->[>>+>]<[<<<]>>[>+>]<<[<<]>>>[>>>]<<<<<<]+>>>[-]<<<[->>[->+<]<[>>[->+<<<->]<]<[<]>>>>>+<<<<<>[>>>[-<<<+>>>]<<<>++++++++[-<++++++>]<.<<<<[+++++[->++++++++<]>.<<<<]<]>>[>[-<+>]<<++++++++[->++++++<]>.<<<<<<[+++++[->>++++++++<<]>>.<<<<<]]>>[+++++[-<++++++++>]<.<<<<]<<<]";
    CHECK(io_exec_bf("20\n40\n", max_program) == "40");
    CHECK(io_exec_bf("12345\n12346\n", max_program) == "12346");
    CHECK(io_exec_bf("0\n0\n", max_program) == "0");
    CHECK(io_exec_bf("54\n0\n", max_program) == "54");
    CHECK(io_exec_bf("54403243425902534563208412432562329562\n49025235105643638569041704312\n", max_program) == "54403243425902534563208412432562329562");

    // https://brainfuck.org/head.b
    const char head_b_program[] = "+>>>>>>>>>>-[,+[-.----------[[-]>]<->]<]";
    CHECK(io_exec_bf("0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15\n16", head_b_program)
        == "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n");

    const char golden_b_program[] = "++++++[>++++++++<-]>+.---.>>>+>>+>++>+>+>+>>+>+++>+>>+>+>+>>+>>>>+>>>>+>++>>>>+>+<>-----[+++++<[>>>]<<<[>>>>>>>>>+<<<<<<<<[>>>>>>>>>+<<<<<<<<<-]<-<<<]>>>>>>+>>>+[<<<]<<<<<[>>>+<<[>>>+<<<-]<-<<<]>>>+<<<<<<<<[<<]>>>>[->[<<<+>>>>[>>]>+<<<[<<]>-]<<<-[>>>+<<<-]+>>>>[>>]+>[-[-[-<->>>>>>[[>>>]>>]<<<<<[>+<-<<<]<<[<<<]>>>[->>>[>>>]>>[>>>]+[<<<]<<[<<<]+>>>]>>>[<[-]+>->>>]<[>>>]<<<[>+++++++++<<<<]<<[<<<]>>>[->[<<+>+>-]<[>+<-]>[>>[>>>]>>>>[>>>]<-<<[<<<]<<<<[<<<]>-]>>[>>>]>>>>[>>>]+[<<<]<<<<[<<<]<[>>+<<-]>+>>>]>>>>[->>>]<<[>>>]<<<[>[-[-[-[-[-[-[-[-[-<->[<+>[-]>+<]]]]]]]]]]<[[>>[<<<+>>>-]<[-]<-<<<]>>>]<<<]>+>[-<-<<<[[<<<]<<]<<<[<<]+>>->>[>>]>>>>>>>-<[[>>>]>>]<]<[-<<<[[<<<]<<]<<<[<<]+[<<]>>->>[>>]>>>>>>[[>>>]>>]<<]<<<[[<<<]<<]]<[->>>>>>>+[<<+>+>-]<-[>+<-]+<[-[-[-[-[-[-[-[-[-[->>-<<<<<<<<<[<<]+>>>>>>>>->>[>>]>>>>>]]]]]]]]]]<<<<<]>]<[->>>>>>>[<<<+>+>>-]<<[>>+<<-]+<[>-<[>>[>>>]>>[>>>]>>[>>>]<<<[-<<<]<<[<<<]<<[<<<]>>>[->[<<+>+>-]<[>+<-]<[>>>>[>>>]>>[>>>]>>[>>>]>++<<<<[<<<]<<[<<<]<<[<<<]<-]>>>>[>>>]>>[>>>]>>[>>>]+[<<<]<<[<<<]<<[<<<]+>>>]<<<[<<<]>-]>>[>>>]>>[>>>]>>[->[<+>>+<-]<[[<+>>+<-]<[>+<-]>->-[<->-[<->-[<->-[<->-[<->-[<->-[<->-[<->-[<->[-]>---------->[-]+>+<<<]]]]]]]]]<]+>>[<+>-]>]<<<[[<<<]<<]>>>>>>[<<+>>>+<-]>[<+>-]<<<[>[[>>>]>>]<+<<<<[[<<<]<<]>>>>-]>[[>>>]>>]>+<<-[>+<-]>[>+++<-[>+++++<-[>--->>+>+<<<<-[>->>>+<<<<-[>+>>>+<<<<-[>+++>>>+<<<<-[>----->>>++<<<<-[>--->>>++<<<<-]]]]]]]]+[[<<<]<<]>>>]>[->[[>>>]>>]+>>>>>+[[<<<]<<]>>>>]<<<<<]>]<[->>>>>>[[>>>]>>]<<<<<[<<<]>>>[-<<<[<<<]<<[<<<]>>[>>>]+>[>>>]>>[>>>]>[<<<<[<<<]<<[<<<]>>[>>>]<<<+>[>>>]>>[>>>]>-]<+>>>]<<<[-<<<]<<[<<<]>>[->>>]<<[<<<]>>>[++++++++<[>-<-]>[>+<-]+>>>]<<<[<<<]>>>>+<[->[<<+>+>-]<[-[-[-[-[-[-[-[-[-[<---------->>>>[-]+>+<<<<[-]]]]]]]]]]]<[>>+<<-]>+>>>]<<[-<]<<[<<<]>>>->[<<+>>-]>>[>>>]<<<[>>+<[>-<<[<<<]>]>[-<<-<]<<]+<[>>+<<-]>[[<<<]<<]<]<<[<<]+>>]>+>[>+++++[>++>++<<-]<-]>>>>>[<<<+>+>+>-]<-[>+<-]+<<[<[<+>-]<<[>>+<<-]>[<+>-]>>-]<<<[-]>>[<+>>>-<<-]++++++[>++++++++<-]>>[<+>--]<.[-]>>[>>>]>>>-----]";
    CHECK(io_exec_bf("", golden_b_program) == "1.618033988749894848204586834365638117");

    const char long_b_program[] = ">+>+>+>+>++<[>[<+++>->>>>>>+>+>+>+>++<[>[<+++>->>>>>>+>+>+>+>++<[>[<+++>->>>>>>+>+>+>+>++<[>[<+++>->>>>>+++[->+++++<]>[-]<<<<<<]<<]>[-]<<<<<]<<]>[-]<<<<<]<<]>[-]<<<<<]<<]>.";
    CHECK(io_exec_bf("", long_b_program) == "\xCA");

    // https://esoteric.sange.fi/brainfuck/bf-source/prog/factor.b.txt
    const char factor_b_program[] = ">>>>>>>>>>>>>>>>>>>>>>>>>>>>>>-<<<<<<<<<+[-[>>>>>>>>>>][-]<<<<<<<<<<[[->>>>>>>>>>+<<<<<<<<<<]<<<<<<<<<<]>>>>>>>>>>,----------]>>>>>>>>>>[------------------------------------->>>>>>>>>->]<[+>[>>>>>>>>>+>]<-<<<<<<<<<<]-[>++++++++++++++++++++++++++++++++++++++++++++++++.------------------------------------------------<<<<<<<<<<<]++++++++++++++++++++++++++++++++++++++++++++++++++++++++++.--------------------------.[-]>>>>>>>>>>>>++<<<<+[ [-]>>[>>>>[-]>[-]>[-]>[-]>[-]>[-]<<<<<<<[->>>+>+<<<<]>>>>>>>>]<<<<<<<<<<[>>>>>>[-<<<<+>>>>]<<<<<<<<<<<<<<<<]>>>>>>>>>>[>[->>>+>>+<<<<<]>>>>>>>>>]<<<<<<<<<<[>>>>>>[-<<<<<+>>>>>]<<<<<<<<<<<<<<<<]>>>>>>>>>>[>>>[-]>>>[-]>[-]>>>]<<<<<<<<<<[<<<<<<<<<<]>>>>>>>>>[-]>>>>>>>+<<<<<<<<[+]+[ ->>[>>>>>>[->++<]>>>>]<<<<<<<<<<[>>>>>>>>[-]>[-]<<<<[->>>++<<<]<<<<<<<<<<<<<<<]>>>>>>>>>>[>>>>>>>>[->+<[->+<[->+<[->+<[->+<[->+<[->+<[->+<[->+<[->--------->>>>>>>>>+<<<<<<<<<<[->+<]]]]]]]]]]]>>]<<<<<<<<<<[>>>>>>>>>[-<+<<<+>>>>]<<<<<<<<<<<<<<<<<<<]>>>>>>>>>>[>>>>>>>[-<+>[-<+>[-<+>[-<+>[-<+>[-<+>[-<+>[-<+>[-<+>[-<--------->>>>>>>>>>>+<<<<<<<<<<[-<+>]]]]]]]]]]]>>>]<<<<<<<<<<[>>>>[->>>+>>+<<<<<]<<<<<<<<<<<<<<]>>>>>>>>>>[>>>>>>>[-<<<+>>>]>>>]<<<<<<<<<<[>>>>>>>>[->-<]>[<<<<<<<<<[<[-]>>>>>>>>>>[-<<<<<<<<<<+>>>>>>>>>>]<<<<<<<<<<<<<<<<<<<]>>>>>>>>>>>>>>>>>>>]<<<<<<<<<<<<<<<<<<<]>>>>>>>>>[+[+[+[+[+[+[+[+[+[+[[-]<+>]]]]]]]]]]]<]>>>>>>>>[<<<<<<[>>>>>>>>[-]>[-]<<<<<[->>>+>+<<<<]>>>>>>]<<<<<<<<<<[>>>>>>>>[-<<<<+>>>>]<<<[->>>+>+<<<<]<<<<<<<<<<<<<<<]>>>>>>>>>>[>>>>>>>>>[-<<<<+>>>>]>]<<<<<<<<<<[>>>>>>>>[-<->]<<<<<<<<<<<<<<<<<<]>>>>>>>>>>[>>>>>>>[->+<[->+<[->+<[->+<[->+<[->+<[->+<[->+<[->+<[->+<[++++++++++[+>-<]>>>>>>>>>>-<<<<<<<<<<]]]]]]]]]]]>>>]>>>>>>>+[[-]<<<<<<<<<<<<<<<<<[>>>>[-]>>>>[-<<<<+>>>>]<<[->>+<<]<<<<<<<<<<<<<<<<]>>>>>>>>>>[>>>>>>>>[->+<<<+>>]>>]<<<<<<<<<<[>>>[->>>>>>+<<<<<<]<<<<<<<<<<<<<]>>>>>>>>>>[>>>>>>>>>[-<<<<<<+>>>>>>[-<<<<<<+>>>>>>[-<<<<<<+>>>>>>[-<<<<<<+>>>>>>[-<<<<<<+>>>>>>[-<<<<<<+>>>>>>[-<<<<<<+>>>>>>[-<<<<<<+>>>>>>[-<<<<<<+>>>>>>[-<<<<<<--------->>>>>>>>>>>>>>>>+<<<<<<<<<<[-<<<<<<+>>>>>>]]]]]]]]]]]>]>>>>>>>]<<<<<<<<<<<<<<<<<[<<<<<<<<<<]>>>>>>>>>>[>>>>>>>>[-]<<[->+<]<[->>>+<<<]>>>>>]<<<<<<<<<<[+>>>>>>>[-<<<<<<<+>>>>>>>[-<<<<<<<->>>>>>+>[-<<<<<<<+>>>>>>>[-<<<<<<<->>>>>>+>[-<<<<<<<+>>>>>>>[-<<<<<<<->>>>>>+>[-<<<<<<<+>>>>>>>[-<<<<<<<->>>>>>+>[-<<<<<<<+>>>>>>>]]]]]]]]]<<<<<<<[->>>>>>>+<<<<<<<]-<<<<<<<<<<]>>>>>>>[-<<<<<<<<<<<+>>>>>>>>>>>]>>>[>>>>>>>[-<<<<<<<<<<<+++++>>>>>>>>>>>]>>>]<<<<<<<<<<[+>>>>>>>>[-<<<<<<<<+>>>>>>>>[-<<<<<<<<->>>>>+>>>[-<<<<<<<<+>>>>>>>>[-<<<<<<<<->>>>>+>>>[-<<<<<<<<+>>>>>>>>[-<<<<<<<<->>>>>+>>>[-<<<<<<<<+>>>>>>>>[-<<<<<<<<->>>>>+>>>[-<<<<<<<<+>>>>>>>>]]]]]]]]]<<<<<<<<[->>>>>>>>+<<<<<<<<]-<<<<<<<<<<]>>>>>>>>[-<<<<<<<<<<<<<+>>>>>>>>>>>>>]>>[>>>>>>>>[-<<<<<<<<<<<<<+++++>>>>>>>>>>>>>]>>]<<<<<<<<<<[<<<<<<<<<<]>>>>>>>>>>>>>>>>]<<<<<<[>>>[->>>>+>+<<<<<]>>>>>>>]<<<<<<<<<<[>>>>>>>[-<<<<+>>>>]<<<<<[->>>>>+>>+<<<<<<<]<<<<<<<<<<<<]>>>>>>>>>>[>>>>>>>[-<<<<<+>>>>>]>>>]<<<<<<<<<<[>>>>>>>>>[-<->]<[<<<<<<<<[<<[-]>>>>>>>>>>[-<<<<<<<<<<+>>>>>>>>>>]<<<<<<<<<<<<<<<<<<]>>>>>>>>>>>>>>>>>>]<<<<<<<<<<<<<<<<<<]>>>>>>>>[>-<[+[+[+[+[+[+[+[+[+[[-]>+<]]]]]]]]]]]>+[ [-]<[-]+>>>>+>>>>>>>>[>>>>>>>>>>]<<<<<<<<<<[<<<<<<[<<<<[<<<<<<<<<<]>>>>+<<<<<<<<<<]<<<<]>>>>>>>>>>>>>>>>>>>>[>>>>>>>>>>]<<<<<<<<<<[<<<<<<<<<<]>>>>-[ [+]>>>>>>>>-<<[>[-]>>[-<<+>>]>>>>>>>]<<<<<<<<<<[+>>[>>>>>>>>+>>]<<-<<<<<<<<<<]-[>>++++++++++++++++++++++++++++++++++++++++++++++++.------------------------------------------------<<<<<<<<<<<<]++++++++++++++++++++++++++++++++.[-]>>>>]>>>>>>[>>[->>>>>+<<<<<[->>>>>+<<<<<[->>>>>+<<<<<[->>>>>+<<<<<[->>>>>+<<<<<[->>>>>+<<<<<[->>>>>+<<<<<[->>>>>+<<<<<[->>>>>+<<<<<[->>>>>--------->>>>>+<<<<<<<<<<[->>>>>+<<<<<]]]]]]]]]]]>>>>>>>>]<<<<<<<<<<[>>>>>>>[-<<<<<+>>>>>]<<<<<<<<<<<<<<<<<]>>>>>>>>>]<]>>[>>>>>>>>>>]<<<<<<<<<<[+>[>>>>>>>>>+>]<-<<<<<<<<<<]-[>++++++++++++++++++++++++++++++++++++++++++++++++.<<<<<<<<<<<]++++++++++.";
    CHECK(io_exec_bf("123\n", factor_b_program) == "123: 3 41\n");
    CHECK(io_exec_bf("123456789123456789\n", factor_b_program) == "123456789123456789: 3 3 7 11 13 19 3607 3803 52579\n");

    CHECK(io_exec_bf("", "++++++++[->-[->-[->-[-]<]<]<]>++++++++[<++++++++++>-]<[>+>+<<-]>-.>-----.>") == "OK");
}

}

