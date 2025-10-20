#include "../src/io_utils.hpp"

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>

namespace {

void assert_equal(const char* test, const std::string& got, const std::string& expected) {
    if (got != expected) {
        std::cerr << "[FAIL] " << test << "\n  expected: \"" << expected
                  << "\"\n  got     : \"" << got << "\"\n";
        std::exit(1);
    }
}

void test_escape() {
    const unsigned char data[] = {'a', '\r', '\n', '\t', '\\', '"', '\x01'};
    std::string escaped = bridge::io::escape(data, sizeof(data));
    assert_equal("escape", escaped, "a\\r\\n\\t\\\\\\\"\\x01");
}

void assert_bytes(const char* test,
                  const std::vector<unsigned char>& got,
                  const std::string& expected) {
    std::string g(reinterpret_cast<const char*>(got.data()), got.size());
    if (g != expected) {
        std::cerr << "[FAIL] " << test << "\n  expected: ";
        for (unsigned char c : expected) {
            std::cerr << std::hex << static_cast<int>(c) << ' ';
        }
        std::cerr << "\n  got     : ";
        for (unsigned char c : got) {
            std::cerr << std::hex << static_cast<int>(c) << ' ';
        }
        std::cerr << std::dec << "\n";
        std::exit(1);
    }
}

void test_normalize_crlf_basic() {
    std::vector<unsigned char> out;
    bool pending_cr = false;
    const unsigned char buf[] = "uci\r\nisready\r\n";
    bridge::io::normalize_crlf(buf, sizeof(buf) - 1, out, pending_cr);
    assert_bytes("normalize_crlf_basic", out, "uci\nisready\n");
    if (pending_cr) {
        std::cerr << "[FAIL] normalize_crlf_basic pending_cr should be false\n";
        std::exit(1);
    }
}

void test_normalize_split_crlf() {
    std::vector<unsigned char> out;
    bool pending_cr = false;
    const unsigned char part1[] = "hello\r";
    const unsigned char part2[] = "\nworld";

    bridge::io::normalize_crlf(part1, sizeof(part1) - 1, out, pending_cr);
    assert_bytes("normalize_split_crlf_part1", out, "");
    if (!pending_cr) {
        std::cerr << "[FAIL] normalize_split_crlf pending_cr should be true after part1\n";
        std::exit(1);
    }

    bridge::io::normalize_crlf(part2, sizeof(part2) - 1, out, pending_cr);
    assert_bytes("normalize_split_crlf_part2", out, "\nworld");
    if (pending_cr) {
        std::cerr << "[FAIL] normalize_split_crlf pending_cr should be false after part2\n";
        std::exit(1);
    }
}

void test_normalize_cr_without_lf() {
    std::vector<unsigned char> out;
    bool pending_cr = false;
    const unsigned char buf[] = "foo\rbar";
    bridge::io::normalize_crlf(buf, sizeof(buf) - 1, out, pending_cr);
    assert_bytes("normalize_cr_without_lf", out, "foo\nbar");
    if (pending_cr) {
        std::cerr << "[FAIL] normalize_cr_without_lf pending_cr should be false\n";
        std::exit(1);
    }
}

void test_flush_pending() {
    std::vector<unsigned char> out;
    bool pending_cr = true;
    if (!bridge::io::flush_pending_cr(out, pending_cr)) {
        std::cerr << "[FAIL] flush_pending expected true\n";
        std::exit(1);
    }
    assert_bytes("flush_pending", out, "\n");
    if (pending_cr) {
        std::cerr << "[FAIL] flush_pending pending_cr should be false\n";
        std::exit(1);
    }
}

}  // namespace

int main() {
    std::atomic<bool> done{false};
    std::thread watchdog([&]() {
        std::this_thread::sleep_for(std::chrono::seconds(5));
        if (!done.load()) {
            std::cerr << "[FAIL] watchdog timeout\n";
            std::abort();
        }
    });

    test_escape();
    test_normalize_crlf_basic();
    test_normalize_split_crlf();
    test_normalize_cr_without_lf();
    test_flush_pending();

    done.store(true);
    watchdog.join();
    std::cout << "All tests passed\n";
    return 0;
}

