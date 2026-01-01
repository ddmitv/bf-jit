#include <snitch/snitch.hpp>
#include <bf-jit.hpp>
#include <algorithm>
#include <string>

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
        case mul_value: return append(ss, "mul_value(*", tok.value, ", @", tok.src_offset, ")@", tok.offset);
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
    std::memset(bf_array, 0x00, std::size(bf_array));

    const auto tokens = bfjit::parse(code);
    bfjit::compile(tokens).run(bf_array);

    return bf_array;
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
        {1, mul_value, 1, 0},
        {2, mul_value, 3, 0},
        {0, set_value, 0},
    }});
    CHECK_THAT(bfjit::parse("+[>+<-]"), check_ir_tokens{{
        {0, add_value, 1},
        {1, mul_value, 1, 0},
        {0, set_value, 0},
    }});
    CHECK_THAT(bfjit::parse("+[->>+<<]"), check_ir_tokens{{
        {0, add_value, 1},
        {2, mul_value, 1, 0},
        {0, set_value, 0},
    }});
    CHECK_THAT(bfjit::parse("+[->--<+-]"), check_ir_tokens{{
        {0, add_value, 1},
        {1, mul_value, 254, 0},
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
        {2, mul_value, 1, 0},
        {0, set_value, 0},
    }});
    CHECK_THAT(bfjit::parse("[-]+++[>+++++<-]>"), check_ir_tokens{{
        {0, set_value, 3},
        {1, mul_value, 5, 0},
        {0, set_value, 0}
    }});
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

}

