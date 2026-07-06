/**
 * @file        : attributable.test.cc
 * @brief       : attributable 运行时属性系统的综合单元测试
 *
 * 测试覆盖矩阵：
 * ┌────────────────────┬─────────────────────────────────────────────────────┐
 * │ 功能维度           │ 测试项                                              │
 * ├────────────────────┼─────────────────────────────────────────────────────┤
 * │ 属性类型宏         │ ATTRIBUTE_READONLY, ATTRIBUTE_READWRITE,            │
 * │                    │ ATTRIBUTE_CALLABLE, ATTRIBUTE(别名)                 │
 * ├────────────────────┼─────────────────────────────────────────────────────┤
 * │ 数据类型           │ int, float, double, bool                            │
 * ├────────────────────┼─────────────────────────────────────────────────────┤
 * │ 接口行为           │ get, set, apply                                     │
 * ├────────────────────┼─────────────────────────────────────────────────────┤
 * │ 边界与异常         │ 访问不存在的属性、set 不存在属性静默忽略、          │
 * │                    │ apply 不存在返回 nullopt、多属性共存                │
 * ├────────────────────┼─────────────────────────────────────────────────────┤
 * │ 类型转换           │ 数值类型 ↔ 字符串、bool 表示、科学计数法、         │
 * │                    │ std::string 特化                                    │
 * ├────────────────────┼─────────────────────────────────────────────────────┤
 * │ 多态与继承         │ 通过 attributable_vv* 基类指针访问、                │
 * │                    │ 多个 derived 类型注册表隔离                         │
 * ├────────────────────┼─────────────────────────────────────────────────────┤
 * │ 线程安全           │ 并发 get 只读属性、并发 get/set 读写属性            │
 * ├────────────────────┼─────────────────────────────────────────────────────┤
 * │ CRTP 编译约束      │ super 必须是 attributable<void,void> 派生类         │
 * └────────────────────┴─────────────────────────────────────────────────────┘
 *
 * 注意：MSVC 不允许在函数局部作用域中定义带有 inline static 数据成员的类，
 * 因此所有测试类均定义在命名空间作用域中，TEST_CASE 仅负责实例化和断言。
 */

#include "doctest.h"
#include <attributable/attributable.h>

#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// ============================================================================
// 测试类定义区（命名空间作用域，避免 MSVC C2246/C2205 错误）
// ============================================================================

namespace test_basic
{
    class empty_derived : public attributable<empty_derived> {};

    class readonly_int_device : public attributable<readonly_int_device>
    {
    public:
        void init() { m_sample_rate.store(48000, std::memory_order_relaxed); }
        ATTRIBUTE_READONLY(int, sample_rate);
    };

    class readwrite_int_device : public attributable<readwrite_int_device>
    {
    public:
        ATTRIBUTE_READWRITE(int, volume);
    };

    class readwrite_float_device : public attributable<readwrite_float_device>
    {
    public:
        ATTRIBUTE_READWRITE(float, gain);
    };

    class readwrite_double_device : public attributable<readwrite_double_device>
    {
    public:
        ATTRIBUTE_READWRITE(double, freq);
    };

    class readwrite_bool_device : public attributable<readwrite_bool_device>
    {
    public:
        ATTRIBUTE_READWRITE(bool, active);
    };

    class readwrite_int64_device : public attributable<readwrite_int64_device>
    {
    public:
        ATTRIBUTE_READWRITE(int64_t, timestamp);
    };

    class readwrite_uint64_device : public attributable<readwrite_uint64_device>
    {
    public:
        ATTRIBUTE_READWRITE(uint64_t, counter);
    };

    class callable_void_noargs : public attributable<callable_void_noargs>
    {
    public:
        bool started = false;
        ATTRIBUTE_CALLABLE(void, start) { started = true; }
    };

    class callable_nonvoid_multiargs : public attributable<callable_nonvoid_multiargs>
    {
    public:
        ATTRIBUTE_CALLABLE(double, add, double a, double b) { return a + b; }
        ATTRIBUTE_CALLABLE(int, multiply, int x, int y) { return x * y; }
    };

    class callable_void_withargs : public attributable<callable_void_withargs>
    {
    public:
        int mode = 0;
        ATTRIBUTE_CALLABLE(void, set_mode, int m) { mode = m; }
    };
} // namespace test_basic

namespace test_edge
{
    class single_attr_device : public attributable<single_attr_device>
    {
    public:
        ATTRIBUTE(int, id);
    };

    class multi_attr_device : public attributable<multi_attr_device>
    {
    public:
        ATTRIBUTE(int, id);
        ATTRIBUTE_READWRITE(float, level);
        ATTRIBUTE_READWRITE(double, freq);
        ATTRIBUTE_CALLABLE(void, reset)
        {
            set_level(0.0f);
            set_freq(0.0);
        }
    };
} // namespace test_edge

namespace test_conversion
{
    // std::string 不是 TriviallyCopyable，无法用于 std::atomic，宏不能直接支持。
    // C++20 起 std::atomic<std::shared_ptr<T>> 受支持，头文件已特化
    // from_chars/to_string<std::shared_ptr<std::string>>，因此可用宏直接声明 string 属性。
    class string_holder : public attributable<string_holder>
    {
    public:
        ATTRIBUTE_READWRITE(std::shared_ptr<std::string>, name);
    };

    class numeric_edge_device : public attributable<numeric_edge_device>
    {
    public:
        ATTRIBUTE_READWRITE(int, count);
        ATTRIBUTE_READWRITE(double, ratio);
    };
} // namespace test_conversion

namespace test_polymorphism
{
    class base_access_device : public attributable<base_access_device>
    {
    public:
        ATTRIBUTE_READWRITE(int, value);
    };

    class type_a : public attributable<type_a>
    {
    public:
        ATTRIBUTE(int, a_only);
    };

    class type_b : public attributable<type_b>
    {
    public:
        ATTRIBUTE(int, b_only);
    };

    class sink : public attributable<sink>
    {
    public:
        ATTRIBUTE_READWRITE(int, sink_level);
    };

    class wave : public attributable<wave, sink>
    {
    public:
        ATTRIBUTE_READWRITE(int, wave_level);
    };
} // namespace test_polymorphism

namespace test_threading
{
    class readonly_device : public attributable<readonly_device>
    {
    public:
        readonly_device() { m_value.store(42, std::memory_order_relaxed); }
        ATTRIBUTE_READONLY(int, value);
    };

    class counter : public attributable<counter>
    {
    public:
        ATTRIBUTE_READWRITE(int, value);
    };
} // namespace test_threading

namespace test_compat
{
    class sink_compat : public attributable<void, void> {};

    class wave_compat : public attributable<wave_compat, sink_compat>
    {
    public:
        ATTRIBUTE(int, sample_rate);
        ATTRIBUTE_READWRITE(int, channels);
        ATTRIBUTE_CALLABLE(void, start) {}
    };
} // namespace test_compat

static test_compat::wave_compat w_compat;

// ============================================================================
// 一、基础功能测试
// ============================================================================

TEST_CASE("attributable<void,void> 作为多态基类")
{
    test_basic::empty_derived d;
    CHECK(std::is_base_of_v<attributable<void, void>, test_basic::empty_derived>);

    attributable_vv* base = &d;
    CHECK(base != nullptr);
}

TEST_CASE("ATTRIBUTE_READONLY — 只读 int 属性")
{
    test_basic::readonly_int_device d;
    d.init();

    CHECK(d.sample_rate() == 48000);
    CHECK(d.get("sample_rate") == std::optional<std::string>("48000"));

    // 只读属性：set 应静默忽略，值不变
    d.set("sample_rate", "96000");
    CHECK(d.sample_rate() == 48000);
    CHECK(d.get("sample_rate") == std::optional<std::string>("48000"));
}

TEST_CASE("ATTRIBUTE_READWRITE — int 属性的 get/set")
{
    test_basic::readwrite_int_device d;
    d.set_volume(50);

    CHECK(d.volume() == 50);
    CHECK(d.get("volume") == std::optional<std::string>("50"));

    d.set("volume", "75");
    CHECK(d.volume() == 75);
    CHECK(d.get("volume") == std::optional<std::string>("75"));
}

TEST_CASE("ATTRIBUTE_READWRITE — float 属性")
{
    test_basic::readwrite_float_device d;
    d.set_gain(1.5f);

    CHECK(d.gain() == doctest::Approx(1.5f));

    d.set("gain", "2.5");
    CHECK(d.gain() == doctest::Approx(2.5f));
}

TEST_CASE("ATTRIBUTE_READWRITE — double 属性")
{
    test_basic::readwrite_double_device d;
    d.set_freq(440.0);

    CHECK(d.freq() == doctest::Approx(440.0));

    d.set("freq", "880.0");
    CHECK(d.freq() == doctest::Approx(880.0));
}

TEST_CASE("ATTRIBUTE_READWRITE — bool 属性")
{
    test_basic::readwrite_bool_device d;
    d.set_active(true);
    CHECK(d.active() == true);
    CHECK(d.get("active") == std::optional<std::string>("true"));

    // 字符串形式（不区分大小写，优先判断）
    d.set("active", "false");
    CHECK(d.active() == false);
    d.set("active", "FALSE");
    CHECK(d.active() == false);
    d.set("active", "False");
    CHECK(d.active() == false);

    d.set("active", "true");
    CHECK(d.active() == true);
    d.set("active", "TRUE");
    CHECK(d.active() == true);
    d.set("active", "True");
    CHECK(d.active() == true);

    d.set("active", "yes");
    CHECK(d.active() == true);
    d.set("active", "YES");
    CHECK(d.active() == true);

    d.set("active", "no");
    CHECK(d.active() == false);
    d.set("active", "NO");
    CHECK(d.active() == false);

    d.set("active", "on");
    CHECK(d.active() == true);
    d.set("active", "ON");
    CHECK(d.active() == true);

    d.set("active", "off");
    CHECK(d.active() == false);
    d.set("active", "OFF");
    CHECK(d.active() == false);

    // trim 空白
    d.set("active", "  true  ");
    CHECK(d.active() == true);
    d.set("active", "  false  ");
    CHECK(d.active() == false);

    // 数字形式：非0开头（1-9）直接为 true
    d.set("active", "1");
    CHECK(d.active() == true);
    d.set("active", "9");
    CHECK(d.active() == true);
    d.set("active", "0");
    CHECK(d.active() == false);
    d.set("active", "+1");
    CHECK(d.active() == true);
    d.set("active", "-1");
    CHECK(d.active() == true);
    d.set("active", "-0");
    CHECK(d.active() == false);

    // 小数
    d.set("active", "0.5");
    CHECK(d.active() == true);
    d.set("active", "0.0");
    CHECK(d.active() == false);
    d.set("active", ".5");
    CHECK(d.active() == true);
    d.set("active", ".0");
    CHECK(d.active() == false);

    // 十六进制
    d.set("active", "0x0");
    CHECK(d.active() == false);
    d.set("active", "0x1");
    CHECK(d.active() == true);
    d.set("active", "0x10");
    CHECK(d.active() == true);
    d.set("active", "0x0A");
    CHECK(d.active() == true);
    d.set("active", "0XFF");
    CHECK(d.active() == true);

    // 二进制
    d.set("active", "0b0");
    CHECK(d.active() == false);
    d.set("active", "0b1");
    CHECK(d.active() == true);
    d.set("active", "0B01");
    CHECK(d.active() == true);

    // 八进制（显式前缀或无前缀）
    d.set("active", "0o0");
    CHECK(d.active() == false);
    d.set("active", "0o7");
    CHECK(d.active() == true);
    d.set("active", "007");
    CHECK(d.active() == true);
    d.set("active", "00");
    CHECK(d.active() == false);

    // 空字符串或无法识别的内容默认 false
    d.set("active", "");
    CHECK(d.active() == false);
    d.set("active", "unknown");
    CHECK(d.active() == false);
}

TEST_CASE("ATTRIBUTE_CALLABLE — void 无参方法")
{
    test_basic::callable_void_noargs d;
    CHECK(d.started == false);

    auto result = d.apply("start", {});
    CHECK(result == std::nullopt);
    CHECK(d.started == true);
}

TEST_CASE("ATTRIBUTE_CALLABLE — 非 void 多参方法")
{
    test_basic::callable_nonvoid_multiargs c;

    auto r1 = c.apply("add", {"3.5", "2.5"});
    REQUIRE(r1.has_value());
    CHECK(std::stod(r1.value()) == doctest::Approx(6.0));

    auto r2 = c.apply("multiply", {"7", "8"});
    REQUIRE(r2.has_value());
    CHECK(r2.value() == "56");
}

TEST_CASE("ATTRIBUTE_CALLABLE — void 带参方法")
{
    test_basic::callable_void_withargs d;
    auto r = d.apply("set_mode", {"42"});
    CHECK(r == std::nullopt);
    CHECK(d.mode == 42);
}

// ============================================================================
// 二、边界情况与错误处理
// ============================================================================

TEST_CASE("get 不存在的属性返回 nullopt")
{
    test_edge::single_attr_device d;
    CHECK(d.get("nonexistent") == std::nullopt);
}

TEST_CASE("set 不存在的属性静默忽略")
{
    test_edge::single_attr_device d;
    CHECK_NOTHROW(d.set("nonexistent", "123"));
    CHECK(d.get("nonexistent") == std::nullopt);
}

TEST_CASE("apply 不存在的属性返回 nullopt")
{
    test_edge::single_attr_device d;
    CHECK(d.apply("nonexistent", {}) == std::nullopt);
}

TEST_CASE("同一类中多属性共存")
{
    test_edge::multi_attr_device d;
    d.set_level(0.5f);
    d.set_freq(1000.0);

    CHECK(d.get("id").has_value());
    CHECK(d.get("level").has_value());
    CHECK(d.get("freq").has_value());

    d.apply("reset", {});
    CHECK(d.level() == doctest::Approx(0.0f));
    CHECK(d.freq() == doctest::Approx(0.0));
}

// ============================================================================
// 三、类型转换系统
// ============================================================================

TEST_CASE("std::shared_ptr<std::string> 类型转换特化")
{
    test_conversion::string_holder h;
    // atomic<shared_ptr<string>> 默认构造为空指针，to_string 返回 ""
    CHECK(h.get("name") == std::optional<std::string>(""));

    h.set("name", "hello");
    CHECK(h.get("name") == std::optional<std::string>("hello"));

    // 直接通过 getter 访问 shared_ptr
    auto ptr = h.name();
    CHECK(static_cast<bool>(ptr));
    CHECK(*ptr == "hello");
}

TEST_CASE("ATTRIBUTE_READWRITE — int64_t 属性")
{
    test_basic::readwrite_int64_device d;

    // 常规值
    d.set_timestamp(1234567890123456789LL);
    CHECK(d.timestamp() == 1234567890123456789LL);
    CHECK(d.get("timestamp") == std::optional<std::string>("1234567890123456789"));

    d.set("timestamp", "-9223372036854775808");
    CHECK(d.timestamp() == INT64_MIN);

    d.set("timestamp", "9223372036854775807");
    CHECK(d.timestamp() == INT64_MAX);
}

TEST_CASE("ATTRIBUTE_READWRITE — uint64_t 属性")
{
    test_basic::readwrite_uint64_device d;

    d.set_counter(18446744073709551615ULL);
    CHECK(d.counter() == 18446744073709551615ULL);
    CHECK(d.get("counter") == std::optional<std::string>("18446744073709551615"));

    d.set("counter", "0");
    CHECK(d.counter() == 0);
}

TEST_CASE("数值类型转换边界 — float 转 int、负数、科学计数法")
{
    test_conversion::numeric_edge_device d;

    // float 字符串写入 int：std::stod -> static_cast<int>
    d.set("count", "3.14");
    CHECK(d.count() == 3);

    // 负数
    d.set("count", "-42");
    CHECK(d.count() == -42);

    // 科学计数法
    d.set("ratio", "1e3");
    CHECK(d.ratio() == doctest::Approx(1000.0));

    // 极小值
    d.set("ratio", "1e-3");
    CHECK(d.ratio() == doctest::Approx(0.001));
}

// ============================================================================
// 四、多态与继承
// ============================================================================

TEST_CASE("通过 attributable_vv 基类指针统一访问")
{
    test_polymorphism::base_access_device d;
    attributable_vv* base = &d;

    base->set("value", "42");
    CHECK(base->get("value") == std::optional<std::string>("42"));
    CHECK(base->apply("value", {}) == std::nullopt);
}

TEST_CASE("不同 derived 类型拥有独立注册表")
{
    test_polymorphism::type_a a;
    test_polymorphism::type_b b;

    CHECK(a.get("a_only").has_value());
    CHECK(a.get("b_only") == std::nullopt);

    CHECK(b.get("b_only").has_value());
    CHECK(b.get("a_only") == std::nullopt);
}

TEST_CASE("多层继承链 — super 为另一个 attributable")
{
    test_polymorphism::wave w;
    w.set_sink_level(10);
    w.set_wave_level(20);

    CHECK(w.sink_level() == 10);
    CHECK(w.wave_level() == 20);

    // 当前 CRTP 实现中，每个 derived 类型拥有独立的静态注册表。
    // wave 的 get/set/apply 仅查找 wave 自己的注册表，不会向上递归到
    // sink 的注册表。因此通过字符串键名访问父类属性在 wave 上返回 nullopt。
    CHECK(w.get("sink_level") == std::nullopt);
    CHECK(w.get("wave_level") == std::optional<std::string>("20"));

    // 纯 sink 对象拥有独立的注册表，可正常访问其属性
    test_polymorphism::sink s;
    s.set_sink_level(99);
    CHECK(s.get("sink_level") == std::optional<std::string>("99"));
}

// ============================================================================
// 五、线程安全
// ============================================================================

TEST_CASE("并发 get 只读属性")
{
    test_threading::readonly_device d;

    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&]() {
            for (int i = 0; i < 5000; ++i) {
                auto r = d.get("value");
                REQUIRE(r.has_value());
                CHECK(r.value() == "42");
            }
        });
    }

    for (auto& t : threads) t.join();
}

TEST_CASE("并发 get/set 读写属性 — 无数据竞争崩溃")
{
    test_threading::counter c;
    c.set_value(0);

    const int num_threads  = 4;
    const int iterations   = 5000;

    std::vector<std::thread> threads;
    for (int t = 0; t < num_threads; ++t) {
        threads.emplace_back([&]() {
            for (int i = 0; i < iterations; ++i) {
                auto v = c.value();
                c.set_value(v + 1);
            }
        });
    }

    for (auto& t : threads) t.join();

    // 读-改-写非原子，最终值不确定，但至少应 >= 0 且不会崩溃
    CHECK(c.value() >= 0);
}

// ============================================================================
// 六、descriptors() 地址一致性测试
// ============================================================================
//
// 设计背景：
//   descriptors() 返回的是 attributable<derived, super> 内部静态注册表
//   registries() 的地址。该注册表采用 Meyer' singleton 模式实现：
//
//     static std::map<...>& registries() {
//         static std::map<...> registries;
//         return registries;
//     }
//
//   因此，同一 derived 类型的所有实例共享同一份静态 map 对象。
//   无论调用多少次 descriptors()、多少个实例调用，返回的指针地址都应相同。
//
// 测试目标：
//   1. 单个实例多次调用：排除 descriptors() 内部存在临时对象或栈分配。
//   2. 多个实例分别调用：验证静态注册表确实在类型级别共享，而非实例级别。
// ============================================================================

namespace test_descriptors
{
    class descriptor_device : public attributable<descriptor_device>
    {
    public:
        ATTRIBUTE_READWRITE(int, value);
    };
} // namespace test_descriptors

TEST_CASE("单个 derived 实例多次调用 descriptors() 返回同一地址")
{
    test_descriptors::descriptor_device d;

    // 同一实例连续两次调用，验证返回值地址稳定
    auto* desc1 = d.descriptors();
    auto* desc2 = d.descriptors();

    CHECK(desc1 == desc2);   // 地址必须完全相同
    CHECK(desc1 != nullptr); // 且不能是空指针
}

TEST_CASE("多个 derived 实例调用 descriptors() 返回同一地址")
{
    test_descriptors::descriptor_device d1;
    test_descriptors::descriptor_device d2;

    // 不同实例分别调用，验证共享同一份静态注册表
    auto* desc1 = d1.descriptors();
    auto* desc2 = d2.descriptors();

    CHECK(desc1 == desc2);   // 地址必须完全相同
    CHECK(desc1 != nullptr); // 且不能是空指针
}

TEST_CASE("descriptors() 返回的 map 内容正确")
{
    test_descriptors::descriptor_device d;
    auto* desc = d.descriptors();
    REQUIRE(desc != nullptr);
    CHECK(desc->size() == 1);
    CHECK(desc->find("value") != desc->end());
}

TEST_CASE("attributable_vv::descriptors(classname) 静态查询")
{
    auto* desc = attributable_vv::descriptors(typo::name<test_descriptors::descriptor_device>());
    REQUIRE(desc != nullptr);
    CHECK(desc->size() == 1);
    CHECK(desc->find("value") != desc->end());
}

TEST_CASE("空类无属性时 descriptors() 返回 nullptr")
{
    test_basic::empty_derived d;
    CHECK(d.descriptors() == nullptr);
}

TEST_CASE("不同 derived 类型的 descriptors 相互隔离")
{
    test_polymorphism::type_a a;
    test_polymorphism::type_b b;

    auto* desc_a = a.descriptors();
    auto* desc_b = b.descriptors();

    REQUIRE(desc_a != nullptr);
    REQUIRE(desc_b != nullptr);
    CHECK(desc_a->find("a_only") != desc_a->end());
    CHECK(desc_a->find("b_only") == desc_a->end());
    CHECK(desc_b->find("b_only") != desc_b->end());
    CHECK(desc_b->find("a_only") == desc_b->end());
}

// ============================================================================
// 七、原始回归测试
// ============================================================================

TEST_CASE("原始回归 — wave_compat 静态实例化")
{
    // 原始测试文件仅定义了静态对象，这里验证其可正常构造且属性已注册
    CHECK(w_compat.get("sample_rate") == std::optional<std::string>("0"));
    CHECK(w_compat.get("channels") == std::optional<std::string>("0"));

    w_compat.set_channels(2);
    CHECK(w_compat.channels() == 2);

    auto r = w_compat.apply("start", {});
    CHECK(r == std::nullopt);
}
