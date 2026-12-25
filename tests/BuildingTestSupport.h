#pragma once

// 建物グラフのテスト用の小さな枠組み（移植元のテストを、形を変えずに持ち込むため）。
// TG_TEST で登録し、TG_CHECK で確かめる。失敗しても残りのテストは続ける。

#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

namespace tg::test {

struct TestCase {
    const char* name;
    std::function<void()> body;
};
inline std::vector<TestCase>& Registry() {
    static std::vector<TestCase> tests;
    return tests;
}
inline int g_failures = 0;

struct Registrar {
    Registrar(const char* name, std::function<void()> body) { Registry().push_back({name, std::move(body)}); }
};
inline void Check(bool condition, const char* expression, const char* file, int line) {
    if (condition) return;
    std::fprintf(stderr, "  失敗: %s (%s:%d)\n", expression, file, line);
    ++g_failures;
}
inline bool Near(float a, float b, float epsilon = 1e-4f) { return std::abs(a - b) <= epsilon; }

}  // namespace tg::test

#define TG_TEST_CONCAT_INNER(a, b) a##b
#define TG_TEST_CONCAT(a, b) TG_TEST_CONCAT_INNER(a, b)
#define TG_TEST(name)                                                                                                  \
    static void TG_TEST_CONCAT(TestBody_, __LINE__)();                                                                 \
    static ::tg::test::Registrar TG_TEST_CONCAT(TestRegistrar_, __LINE__)(name, &TG_TEST_CONCAT(TestBody_, __LINE__)); \
    static void TG_TEST_CONCAT(TestBody_, __LINE__)()
#define TG_CHECK(expression) ::tg::test::Check((expression), #expression, __FILE__, __LINE__)
