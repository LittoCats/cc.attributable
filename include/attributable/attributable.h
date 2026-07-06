/**
 * @author      : 程巍巍 (littocats@gmail.com)
 * @file        : attributable.h
 * @created     : Friday May 29, 2026 13:11:44
 *
 * @uuid        : 258cf8d68093eba621a9fc885c699084
 *
 * ============================================================================
 *  attributable —— 运行时属性系统（Runtime Attribute System）
 * ============================================================================
 *
 * 一、设计目标（Design Goals）
 * ============================================================================
 * 为 C++ 对象提供一种类型安全、零额外运行时开销（ per-access ）的运行时属性
 * 访问机制。核心诉求是：在编译期保留 C++ 的类型安全和性能优势的同时，允许
 * 外部系统（配置脚本、调试工具、 bindings 等）通过字符串键名在运行时动态
 * 查询和修改对象内部状态。
 *
 * 传统方案对比：
 *   • 纯虚接口 + 手动 switch/case：每增加一个属性需要修改集中式分发代码，
 *     违背开闭原则，且属性与类定义分离，维护困难。
 *   • std::map<std::string, std::any>：丧失类型安全，取值需要手动类型转换，
 *     运行时类型错误难以排查；且 std::any 有额外的堆分配和类型擦除开销。
 *   • 反射（如 C++23 静态反射、或第三方库）：语言标准滞后，依赖复杂，且往往
 *     生成大量元数据，二进制体积膨胀。
 *
 * 本方案选择 CRTP + 宏生成 + 静态注册表的组合，兼顾了类型安全、性能、
 * 可维护性和编译器兼容性（C++17 即可）。
 *
 *
 * 二、适用场景（Applicable Scenarios）
 * ============================================================================
 * 1. 动态配置系统
 *    从 JSON/YAML/命令行读取键值对，通过 set("key", "value") 直接注入到
 *    C++ 对象中，无需为每个配置项编写重复的解析和赋值代码。
 *
 * 2. 脚本语言绑定（JS/Python/Lua 等）
 *    当 C++ 对象需要暴露给脚本环境时，脚本侧通常以字符串索引属性。
 *    继承 attributable 后，脚本引擎只需统一调用 get/set/apply，无需为每个
 *    类手写胶水代码。
 *
 * 3. 运行时调试与遥测
 *    在调试面板或远程诊断工具中，通过属性名实时读取传感器（Sensor）、
 *    处理器（Processor）等对象的内部状态，无需重新编译或插入临时日志。
 *
 * 4. 自动化测试与 Mock
 *    测试框架可通过字符串键名批量注入输入、验证输出，降低测试代码与
 *    实现细节的耦合度。
 *
 *
 * 三、不适用场景（Limitations & Anti-patterns）
 * ============================================================================
 * • 高频热点路径：虽然单次访问仅为 O(log N) 的 map 查找，但相比直接成员访问
 *   仍有数个数量级的差距。若属性访问位于音频采样、视频帧处理等高频循环中，
 *   应在初始化阶段缓存指针或改用直接访问。
 *
 * • 需要编译期常量折叠的场景：属性名是运行时字符串，无法用于模板元编程或
 *   constexpr 上下文。
 *
 * • 复杂结构化数据：当前仅支持原子标量类型（int, float, double, bool 等）
 *   和简单方法转发。嵌套对象、变长数组等需要额外序列化层。
 *
 * • 跨 DLL/动态库边界：静态注册表位于模板实例的私有作用域中，若 derived 类
 *   定义与使用分布在不同动态库，可能因静态初始化顺序或符号可见性问题导致
 *   注册表不完整。建议在同一 TU 或静态链接范围内使用。
 *
 *
 * 四、架构设计（Architecture）
 * ============================================================================
 * 三层结构（从下至上）：
 *
 * ┌──────────────────────────────────────────────────────────────────────┐
 * │ 第三层：ATTRIBUTE_* 宏                                               │
 * │ 职责：声明属性，自动生成：                                           │
 * │        • 原子存储成员（std::atomic<T> m_name）                       │
 * │        • 类型安全的 getter / setter                                  │
 * │        • 静态注册代码（inline static bool）                          │
 * │ 使用位置：derived 类内部 public/protected 区域                       │
 * ├──────────────────────────────────────────────────────────────────────┤
 * │ 第二层：attributable<derived, super>                                 │
 * │ 职责：实现虚拟接口（get/set/apply/descriptors），                    │
 * │       通过 static_cast<derived*> 完成 CRTP 向下转型，                │
 * │       所有接口均查询 attributable<void, void> 的全局注册表           │
 * ├──────────────────────────────────────────────────────────────────────┤
 * │ 第一层：attributable<void, void>                                     │
 * │ 职责：定义纯虚接口与类型转换工具（to_string / from_chars /           │
 * │       forward_apply），作为整个继承体系的公共基类                    │
 * └──────────────────────────────────────────────────────────────────────┘
 *
 *
 * 五、方案选择：为什么用 CRTP？（Why CRTP?）
 * ============================================================================
 * 1. 类型安全零开销
 *    传统多态通过虚函数表实现动态派发，每次调用有间接跳转开销。CRTP 在编译期
 *    确定 derived 类型，attributable<derived, super>::get 中的
 *    static_cast<derived*>(this) 可被编译器完全内联和优化，生成的机器码与
 *    直接调用成员函数几乎相同。
 *
 * 2. 按类名隔离的全局注册表
 *    所有属性统一注册到 attributable<void, void> 的静态 s_reg_descriptors
 *    中，外层 key 为类名（typo::name<derived>()），内层 key 为属性名。
 *    这保证了同一程序中不同类的属性不会冲突，同时单个类的查找复杂度仍为
 *    O(log M)（M 为该类的属性数）。
 *
 * 3. 非侵入式扩展
 *    现有类只需改为继承 attributable<自身, 原父类> 并插入宏即可，不破坏
 *    原有继承体系和接口约定。
 *
 *
 * 六、静态注册机制（Static Registration）
 * ============================================================================
 * ATTRIBUTE 宏生成如下模式的代码：
 *
 *   inline static bool s_attr_reg_name = []() {
 *       attributable<void, void>::s_reg_descriptors[std::string(typo::name<self>())]["name"] = {
 *           reinterpret_cast<attributable<void, void>::getter_func>(&s_attr_get_name),
 *           reinterpret_cast<attributable<void, void>::setter_func>(&s_attr_set_name),
 *           nullptr
 *       };
 *       return true;
 *   }();
 *
 * 关键设计决策：
 * • inline static 变量（C++17）：保证多个 TU 包含同一头文件时只有一份实例，
 *   且初始化线程安全（由编译器注入的守卫变量保证）。
 *
 * • Lambda 立即执行：利用 lambda 的副作用在程序启动前完成注册，无需显式
 *   调用初始化函数。相比传统的 static struct registrar {} g_registrar; ，
 *   lambda 允许在局部作用域内直接写入 attributable<void, void> 的全局注册表。
 *
 * • 返回 bool 而非 void：某些编译器/链接器可能对纯副作用的 void 表达式
 *   进行优化删除（虽然 C++17 inline static 已大幅降低此风险）。返回 bool
 *   并赋值给变量，确保该对象有明确的外部可观察状态，防止被优化掉。
 *
 * 初始化顺序注意：
 *   同一 TU 内的静态初始化顺序遵循定义顺序；跨 TU 顺序未定义。因此，
 *   若某个全局函数在 main() 之前尝试通过字符串访问属性，需确保目标类的
 *   定义（及宏展开）所在的 TU 已被链接。通常这不成问题，因为访问方必然
 *   包含或链接了该类的定义。
 *
 *
 * 七、线程安全模型（Thread Safety）
 * ============================================================================
 * 1. 属性存储层：所有由宏生成的属性底层均为 std::atomic<T>，读写使用
 *    acquire/release 内存序，保证跨线程的可见性。这是无锁的，性能接近
 *    原始类型。
 *
 * 2. 注册表层：std::map 的写入仅发生在静态初始化阶段（程序启动前），
 *    此后为只读。因此运行时并发 get/set/apply 无需对 map 加锁。
 *    若需要在运行时动态增删属性（本设计不支持），则需额外同步。
 *
 * 3. apply 转发：forward_apply 调用的成员方法本身的线程安全性由用户保证，
 *    框架仅负责参数转换和调用。
 *
 *
 * 八、类型转换系统（Type Conversion）
 * ============================================================================
 * 字符串 ↔ 数值类型的双向转换在 attributable<void, void> 中实现：
 *
 *   from_chars<T>(string) → T          // 默认使用 std::from_chars / std::stod
 *   to_string<T>(T)       → string     // 默认使用 std::to_string
 *
 * 扩展方式：
 *   若需支持自定义类型（如枚举、自定义结构体），只需在包含本头文件之后，
 *   对 attributable<void, void> 进行显式模板特化即可：
 *
 *     template<> my_enum attributable<void, void>::from_chars<my_enum>(std::string_view s);
 *     template<> std::string attributable<void, void>::to_string<my_enum>(const my_enum& e);
 *
 * 自定义结构体作为属性类型的约束：
 *   ATTRIBUTE / ATTRIBUTE_READWRITE 宏生成的底层存储为 std::atomic<T>，
 *   因此 T 必须满足 Trivially Copyable（无用户定义的拷贝/移动构造函数、
 *   无虚函数、无非平凡成员如 std::string 等）。若结构体包含 std::string、
 *   std::vector 等需要堆管理的成员，需改用 std::shared_ptr<T> 包装
 *   （需 C++20 的 std::atomic<std::shared_ptr<T>> 支持）。
 *
 *   原理：宏展开后的 setter 等价于 that->set_name(from_chars<T>(attr))，
 *   getter 等价于 return to_string(that->name())。因此只要提供了
 *   from_chars / to_string 特化，宏即可自动完成序列化与反序列化。
 *
 *
 * 九、宏使用说明（Macro Reference）
 * ============================================================================
 * 1. ATTRIBUTE_READONLY(type, name)
 *    • 生成：原子成员 m_name、public getter name()、注册代码
 *    • 运行时：支持 get("name")，set("name", ...) 无操作
 *    • 适用：状态量、传感器读数、计算缓存等不允许外部修改的值
 *
 * 2. ATTRIBUTE_READWRITE(type, name)
 *    • 生成：原子成员 m_name、public getter name()、public setter set_name()、
 *            注册代码
 *    • 运行时：支持 get("name") 和 set("name", "value")
 *    • 适用：配置参数、可调控的运行时变量
 *
 * 3. ATTRIBUTE_CALLABLE(ret_type, name, ...)
 *    • 生成：将成员方法 name 包装为 apply("name", {args...}) 可调用的形式
 *    • 参数列表中的类型需支持 from_chars<T>() 转换
 *    • 若 ret_type 为 void，apply 返回 std::nullopt；否则返回字符串化结果
 *    • 适用：需要原子性操作或复合逻辑（如 reset()、calibrate(a, b)）
 *
 * 4. ATTRIBUTE(type, name)
 *    • 等价于 ATTRIBUTE_READWRITE(type, name)，为最常用的默认快捷形式
 *
 * 所有宏均应在 derived 类的 public 或适当访问区域内使用。宏展开后会切换
 * 访问控制（public/private），使用位置不当可能导致后续成员访问级别错误。
 */

#ifndef ATTRIBUTABLE_H
#define ATTRIBUTABLE_H

#include <atomic>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <typo/typo.h>
#include <vector>

// 前置声明：非特化的 attributable 模板
// 只有 <void, void> 特化和 <derived, super> 偏特化两种合法形式
template <class derived, class super> class attributable;

/**
 * @brief 属性系统的根基类，定义公共虚接口和类型转换/方法转发工具。
 *
 * 所有 attributable<derived, super> 最终都继承自此类，因此可以统一以
 * attributable<void, void>* 或 attributable_vv* 指针存储和访问不同 derived
 * 类型的对象（多态容器场景）。
 */
template <> class attributable<void, void>
{
  public:
    using getter_func  = std::string (*)(void*);
    using setter_func  = void (*)(void*, const std::string&);
    using applier_func = std::optional<std::string> (*)(void*, const std::vector<std::string>&);
    using descriptor   = std::tuple<getter_func, setter_func, applier_func>;

  public:
    virtual ~attributable()                                                                                = default;
    virtual void                                     set(const std::string& name, const std::string& attr) = 0;
    virtual std::optional<std::string>               get(const std::string& name)                          = 0;
    virtual std::optional<std::string>               apply(const std::string& name, const std::vector<std::string>& args) = 0;
    virtual const std::map<std::string, descriptor>* descriptors() const                                                  = 0;

  protected:
    /**
     * @name 类型转换系统（Type Conversion）
     * @brief 负责属性值在「字符串」与「实际类型」之间的双向转换。
     *
     * 框架内置支持以下类型：
     * | 类型类别       | to_string                     | from_chars                          |
     * |----------------|-------------------------------|-------------------------------------|
     * | 整数 (int/uint各宽度) | std::to_string       | std::from_chars（精确、无分配）      |
     * | float          | std::to_string               | std::stod（支持科学计数法/INF/NaN） |
     * | double         | std::to_string               | std::stod（支持科学计数法/INF/NaN） |
     * | bool           | "true" / "false"             | 语义解析（true/yes/on/非零数=真）   |
     * | std::string    | 原样返回                      | 原样拷贝                            |
     * | std::shared_ptr<std::string> | 解引用或 "" | 构造新 shared_ptr<string>           |
     *
     * 需要自定义特化的场景：
     * • 枚举类型：将整数值或字符串映射为枚举常量。
     * • 自定义标量结构体（如 Color{R,G,B}、Vec3{x,y,z}）：提供序列化/反序列化格式。
     * • 需要特殊字符串格式的类型（如日期时间、UUID、路径等）。
     *
     * 自定义特化方法：
     * 在包含本头文件之后，对 attributable<void, void> 进行显式模板特化：
     * @code
     *   template<> my_enum attributable<void, void>::from_chars<my_enum>(std::string_view s);
     *   template<> std::string attributable<void, void>::to_string<my_enum>(const my_enum& e);
     * @endcode
     *
     * 约束：若类型用于 ATTRIBUTE / ATTRIBUTE_READWRITE 宏，其底层存储为
     * std::atomic<T>，因此 T 必须满足 Trivially Copyable。含堆管理成员
     *（如 std::string、std::vector）的类型需改用 std::shared_ptr<T> 包装
     *（需 C++20 的 std::atomic<std::shared_ptr<T>> 支持）。
     *
     * 参数统一使用 std::string_view，比 const std::string& 更轻量，且与
     * std::from_chars 的 (const char*, const char*) 风格一致。
     */
    ///@{
    template <typename T> static std::string to_string(const T& attr) { return std::to_string(attr); }
    template <typename T> static T           from_chars(std::string_view attr)
    {
        T val{};
        std::from_chars(attr.data(), attr.data() + attr.size(), val);
        return val;
    }

    template <> float  from_chars<float>(std::string_view attr) { return static_cast<float>(std::stod(std::string(attr))); }
    template <> double from_chars<double>(std::string_view attr) { return std::stod(std::string(attr)); }

    // float/double 序列化：std::format 默认 {} 是 shortest round-trip
    //   例：0.0 -> "0"，0.5 -> "0.5"，1.234567 -> "1.234567"
    //   例：1e-7 -> "1e-07"（科学计数法），inf -> "inf"
    template <> std::string to_string<float>(const float& attr)  { return std::format("{}", attr); }
    template <> std::string to_string<double>(const double& attr) { return std::format("{}", attr); }

    template <> std::string from_chars<std::string>(std::string_view attr) { return std::string(attr); }
    template <> std::string to_string<std::string>(const std::string& attr) { return attr; }

    template <> std::shared_ptr<std::string> from_chars<std::shared_ptr<std::string>>(std::string_view attr)
    {
        return std::make_shared<std::string>(attr);
    }

    template <> std::string to_string<std::shared_ptr<std::string>>(const std::shared_ptr<std::string>& attr)
    {
        return attr ? *attr : "";
    }

    template <> bool from_chars<bool>(std::string_view attr)
    {
        // 1. 字符串语义匹配（不区分大小写，trim 前后空白）
        std::string lower;
        lower.reserve(attr.size());
        for (unsigned char c : attr) lower.push_back(static_cast<char>(std::tolower(c)));

        size_t start = lower.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) return false;
        size_t      end = lower.find_last_not_of(" \t\r\n");
        std::string t   = lower.substr(start, end - start + 1);

        if (t == "true" || t == "yes" || t == "on") return true;
        if (t == "false" || t == "no" || t == "off") return false;

        // 2. 数字判断（简化逻辑）
        size_t i = 0;
        if (i < t.size() && (t[i] == '+' || t[i] == '-')) ++i;
        if (i >= t.size()) return false;

        char first = t[i];

        // 非0开头（1-9）：十进制非零 -> true
        if (first >= '1' && first <= '9') return true;

        // 0 开头：可能是小数、其他进制或纯0
        if (first == '0')
        {
            if (i + 1 >= t.size()) return false; // 纯 "0"

            char second = t[i + 1];

            // 小数：0.xxx，小数点后有非零数字即 true
            if (second == '.')
            {
                for (size_t j = i + 2; j < t.size(); ++j)
                {
                    if (t[j] >= '1' && t[j] <= '9') return true;
                }
                return false; // 0.0 或 0.
            }

            // 其他进制前缀：0x / 0b / 0o
            if (second == 'x' || second == 'X' || second == 'b' || second == 'B' || second == 'o' || second == 'O')
            {
                for (size_t j = i + 2; j < t.size(); ++j)
                {
                    char c = t[j];
                    // 非0的合法数字字符（1-9, a-f, A-F）
                    if ((c >= '1' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) return true;
                }
                return false; // 0x0, 0b0, 0o0 等
            }

            // 八进制：0 后接 0-7
            for (size_t j = i + 1; j < t.size(); ++j)
            {
                if (t[j] >= '1' && t[j] <= '7') return true;
                if (t[j] < '0' || t[j] > '7') break; // 非法八进制字符
            }
            return false; // 纯0或0后跟0
        }

        // 单独的小数形式 .5（不以0开头）
        if (first == '.')
        {
            for (size_t j = i + 1; j < t.size(); ++j)
            {
                if (t[j] >= '1' && t[j] <= '9') return true;
            }
            return false; // .0 或 .
        }

        // 无法识别的字符串默认返回 false
        return false;
    }

    template <> std::string to_string<bool>(const bool& attr) { return attr ? "true" : "false"; }

    /**
     * @brief 将字符串参数包转发为对成员方法 method 的调用（实现细节）。
     *
     * @tparam T       derived 类型
     * @tparam Ret     方法返回类型
     * @tparam Args    方法参数类型列表
     * @tparam Is      参数索引序列（由编译器自动生成）
     *
     * 实现使用 std::index_sequence 展开参数包，对每个 args[Is] 调用
     * from_chars<Args>() 完成从字符串到实参类型的转换。
     *
     * C++17 if constexpr 用于区分 void 返回（返回 std::nullopt）和
     * 非 void 返回（返回 to_string() 字符串化结果）。
     *
     * @note 本函数为 protected，不直接对外暴露。实际调用应通过 forward_apply()。
     */
    template <typename T, typename Ret, typename... Args, size_t... Is>
    static std::optional<std::string> forward_apply_impl(T*                              instance, Ret (T::*method)(Args...),
                                                         const std::vector<std::string>& args, std::index_sequence<Is...>)
    {

        if constexpr (std::is_void_v<Ret>)
        {
            (instance->*method)(from_chars<Args>(args[Is])...);
            return std::nullopt;
        }
        else
        {
            return to_string((instance->*method)(from_chars<Args>(args[Is])...));
        }
    }

    /**
     * @brief apply 转发入口，自动推导参数包和生成索引序列。
     *
     * 调用方（宏生成的 s_attr_apply_xxx）只需传入实例、成员方法指针和
     * 原始字符串参数向量，无需手动构造 index_sequence。
     *
     * @note 本函数为 protected，仅对派生类及宏展开代码可见。外部代码通过
     *       apply(name, args) 虚接口间接调用。
     */
    template <typename T, typename Ret, typename... Args>
    static std::optional<std::string> forward_apply(T*                              instance, Ret (T::*method)(Args...),
                                                    const std::vector<std::string>& args)
    {

        return forward_apply_impl(instance, method, args, std::index_sequence_for<Args...>{});
    }

  public:
    /**
     * @brief 按类名查询全局注册表，返回该类对应的属性描述符映射。
     * @param classname 类型名称（通常由 typo::name<T>() 生成）。
     * @return 若该类已注册属性，返回指向其描述符映射的指针；否则返回 nullptr。
     *
     * @note 本函数查询的是 attributable<void, void>::s_reg_descriptors 全局表，
     *       该表在静态初始化阶段由 ATTRIBUTE_* 宏填充，运行时为只读。
     */
    static const std::map<std::string, descriptor>* descriptors(std::string_view classname)
    {
        auto it = s_reg_descriptors.find(std::string(classname));
        if (it == s_reg_descriptors.end()) return nullptr;
        return &it->second;
    }

  protected:
    inline static std::map<std::string, std::map<std::string, descriptor>> s_reg_descriptors = {};
};

/**
 * @brief CRTP 基类模板，为 derived 类型注入运行时属性能力。
 *
 * @tparam derived  最终使用方的类型（如 class my_class : public attributable<my_class, ...>）
 * @tparam super    原有的父类，必须直接或间接继承自 attributable<void, void>。
 *                  默认为 attributable<void, void>，即作为继承链的根使用。
 *
 * 每个不同的 derived 类型会实例化出一份独立的静态注册表（registries()），
 * 从而实现属性隔离和 O(log M) 的查找复杂度（M 为单个类的属性数量）。
 */
template <class derived, class super = attributable<void, void>> class attributable : public super
{
    // 编译期约束：super 必须是 attributable<void, void> 的派生类，
    // 确保虚接口（get/set/apply）在整个继承链中可见。
    static_assert(std::is_base_of_v<attributable<void, void>, super>, "super must be a base class of attributable<void, void>");

  public:
    // 从基类继承 descriptor 类型定义，避免两处重复且保证一致性
    using descriptor = typename super::descriptor;

  public:
    // 完美转发构造函数，将参数透传给 super，避免在 attributable 层引入
    // 额外的构造开销或限制。
    template <class... args> explicit attributable(args&&... a) : super(std::forward<args>(a)...) { }

    /**
     * @brief 获取名为 name 的属性的字符串表示。
     * @return 若属性存在且有 getter，返回其值；否则返回 std::nullopt。
     *         若该类无任何属性（descriptors 为 nullptr），同样返回 std::nullopt。
     *
     * 时间复杂度：O(log M)，M 为当前类的属性数。
     */
    std::optional<std::string> get(const std::string& name) override
    {
        auto descriptors = this->descriptors();
        if (descriptors == nullptr) return std::nullopt;
        auto it = descriptors->find(name);
        if (it == descriptors->end()) return std::nullopt;
        // 转回函数定义时的原始签名再调用，规避通过不匹配类型调用函数的 UB
        auto getter = reinterpret_cast<typename self::getter>(std::get<0>(it->second));
        if (getter == nullptr) return std::nullopt;
        return getter(static_cast<derived*>(this));
    }

    /**
     * @brief 设置名为 name 的属性值。
     * @param attr 字符串形式的值，将由 setter 中的 from_chars<T>() 转为实际类型。
     *
     * 若属性不存在、无 setter、name 为只读属性，或该类无任何属性，
     * 本调用均静默返回。这种失败静默的设计是为了让外部批量配置脚本
     * 无需预先知道每个属性的精确访问权限；如需严格错误处理，可先 get() 验证。
     */
    void set(const std::string& name, const std::string& attr) override
    {
        auto descriptors = this->descriptors();
        if (descriptors == nullptr) return;
        auto it = descriptors->find(name);
        if (it == descriptors->end()) return;
        auto setter = reinterpret_cast<typename self::setter>(std::get<1>(it->second));
        if (setter == nullptr) return;
        setter(static_cast<derived*>(this), attr);
    }

    /**
     * @brief 调用名为 name 的方法（动作/命令）。
     * @param args 参数字符串列表，将按顺序转为方法参数类型。
     * @return 若方法返回 void，返回 std::nullopt；否则返回字符串化结果。
     *         若该类无任何属性（descriptors 为 nullptr），同样返回 std::nullopt。
     *
     * 适用于触发计算、状态转换等需要原子性或复合逻辑的操作。
     */
    std::optional<std::string> apply(const std::string& name, const std::vector<std::string>& args) override
    {
        auto descriptors = this->descriptors();
        if (descriptors == nullptr) return std::nullopt;
        auto it = descriptors->find(name);
        if (it == descriptors->end()) return std::nullopt;
        auto applier = reinterpret_cast<typename self::applier>(std::get<2>(it->second));
        if (applier == nullptr) return std::nullopt;
        return applier(static_cast<derived*>(this), args);
    }

    /**
     * @brief 返回当前 derived 类型的属性注册表的只读视图。
     *
     * 设计要点：
     * • 从 attributable_vv 的全局注册表 s_reg_descriptors 中按类名查询，
     *   因此同一 derived 类型的所有实例返回的指针地址始终相同。
     * • 返回的 map 中存储的是统一签名的函数指针三元组 (void* 参数版本)，
     *   仅用于元数据遍历和反射。框架内部 get/set/apply 在调用前会将其
     *   reinterpret_cast 回 derived* 原始签名，保证调用行为标准合规。
     * • 使用 static 局部变量缓存查询结果，避免每次调用都重复查找全局 map，
     *   首次调用后复杂度降为 O(1)。
     *
     * 典型用途：
     *   运行时反射、调试面板、属性绑定工具等需要枚举对象全部属性的场景。
     */
    const std::map<std::string, descriptor>* descriptors() const override
    {
        // 显式限定 attributable<void,void> 以避开派生类虚函数的命名隐藏
        static auto descriptors = attributable<void, void>::descriptors(typo::name<derived>());
        return descriptors;
    }

  protected:
    // 别名：方便宏展开时引用 derived 类型，避免在宏定义中直接写 derived
    // 导致因派生类名与模板参数名冲突而出现的编译错误。
    using self = derived;

    // 类型安全的函数指针：与基类 descriptor 中的 void* 版本对应，
    // 在 get/set/apply 内部通过 reinterpret_cast 完成类型擦除与还原。
    // 使用原始函数指针而非 std::function，消除类型擦除和堆分配开销。
    using getter  = std::string (*)(derived*);
    using setter  = void (*)(derived*, const std::string&);
    using applier = std::optional<std::string> (*)(derived*, const std::vector<std::string>&);
};

// 别名：简化指针类型书写，如 attributable_vv* p = new my_class();
using attributable_vv = attributable<void, void>;

/**
 * @def ATTRIBUTE_READONLY(type, attr)
 * @brief 声明一个只读运行时属性。
 *
 * 展开后生成：
 *   • public: type attr() const;          // 原子读取，acquire 语义
 *   • private: std::atomic<type> m_attr;  // 实际存储
 *   • private: static getter 函数和注册变量
 *
 * 写入途径：只能通过类自身的内部逻辑修改 m_attr（如 protected/private
 * 方法或友元），外部仅能通过 get("attr") 查询。
 */
#define ATTRIBUTE_READONLY(type, attr)                                                                                         \
  public:                                                                                                                      \
    type attr() const                                                                                                          \
    {                                                                                                                          \
        return m_##attr.load(std::memory_order_acquire);                                                                       \
    }                                                                                                                          \
                                                                                                                               \
  private:                                                                                                                     \
    std::atomic<type>  m_##attr;                                                                                               \
    static std::string s_attr_get_##attr(self* that)                                                                           \
    {                                                                                                                          \
        return to_string(that->attr());                                                                                        \
    }                                                                                                                          \
    inline static bool s_attr_reg_##attr = []()                                                                                \
    {                                                                                                                          \
        attributable<void, void>::s_reg_descriptors[std::string(typo::name<self>())][#attr] = {                                \
            reinterpret_cast<attributable<void, void>::getter_func>(&s_attr_get_##attr), nullptr, nullptr};                    \
        return true;                                                                                                           \
    }()

/**
 * @def ATTRIBUTE_READWRITE(type, attr)
 * @brief 声明一个可读写的运行时属性。
 *
 * 在 READONLY 的基础上增加：
 *   • public: void set_attr(const type& value);  // 原子写入，release 语义
 *   • private: static setter 函数
 *
 * 外部可通过 get("attr") 读取、set("attr", "value") 修改。
 * 注意：set 的参数为字符串，内部通过 from_chars<type>(string) 转换，
 * 若转换失败（如非法浮点字符串），将抛出 std::invalid_argument 或
 * std::out_of_range（由 std::stod 抛出）。生产环境建议在外部预校验。
 */
#define ATTRIBUTE_READWRITE(type, attr)                                                                                        \
  public:                                                                                                                      \
    type attr() const                                                                                                          \
    {                                                                                                                          \
        return m_##attr.load(std::memory_order_acquire);                                                                       \
    }                                                                                                                          \
    void set_##attr(const type& value)                                                                                         \
    {                                                                                                                          \
        m_##attr.store(value, std::memory_order_release);                                                                      \
    }                                                                                                                          \
                                                                                                                               \
  private:                                                                                                                     \
    std::atomic<type>  m_##attr;                                                                                               \
    static std::string s_attr_get_##attr(self* that)                                                                           \
    {                                                                                                                          \
        return to_string(that->attr());                                                                                        \
    }                                                                                                                          \
    static void s_attr_set_##attr(self* that, const std::string& value)                                                        \
    {                                                                                                                          \
        that->set_##attr(from_chars<type>(value));                                                                             \
    }                                                                                                                          \
    inline static bool s_attr_reg_##attr = []()                                                                                \
    {                                                                                                                          \
        attributable<void, void>::s_reg_descriptors[std::string(typo::name<self>())][#attr] = {                                \
            reinterpret_cast<attributable<void, void>::getter_func>(&s_attr_get_##attr),                                       \
            reinterpret_cast<attributable<void, void>::setter_func>(&s_attr_set_##attr), nullptr};                             \
        return true;                                                                                                           \
    }()

/**
 * @def ATTRIBUTE_CALLABLE(type, attr, ...)
 * @brief 将成员方法暴露为运行时可调用的命令。
 *
 * 与 READONLY/READWRITE 不同，本宏不生成原子存储成员，而是直接包装
 * 已有的成员方法签名。参数列表需完整写出类型和形参名，例如：
 *
 *   ATTRIBUTE_CALLABLE(void, reset, int mode)
 *   ATTRIBUTE_CALLABLE(double, add, double a, double b)
 *
 * 运行时调用方式：
 *   apply("reset", {"1"});               // 调用 reset(1)
 *   apply("add", {"3.14", "2.71"});      // 调用 add(3.14, 2.71)，返回 "5.85"
 *
 * 参数约束与注意事项：
 * • 参数必须是值类型，不能是引用（&）、const 引用（const &）或指针（*）。
 *   原因：宏内部通过 forward_apply → from_chars<Args>(args[Is])... 完成
 *   字符串到实参的转换。from_chars<T> 的所有重载均按值返回 T，若 Args 为
 *   引用类型，则产生「将右值临时对象绑定到非 const 引用」或「返回局部
 *   变量引用」的编译错误 / UB。即使显式特化 from_chars<const T&>，
 *   主模板亦不会自动匹配，需额外维护且语义混乱，故统一禁止。
 * • 不支持输出参数：由于实参由 from_chars 从输入字符串生成（纯输入），
 *   方法无法通过参数向调用方回写数据。
 * • 参数类型必须支持 from_chars<T>()，即算术类型或已特化的自定义类型。
 * • 不支持重载方法：宏展开后的函数指针 &self::attr 必须能唯一确定重载版本；
 *   若有重载，需显式 static_cast<Ret (self::*)(Args...)>(&self::attr)。
 * • 默认参数不会被捕获：apply 传参个数必须与形参个数严格一致。
 */
#define ATTRIBUTE_CALLABLE(type, attr, ...)                                                                                    \
  private:                                                                                                                     \
    static std::optional<std::string> s_attr_apply_##attr(self* that, const std::vector<std::string>& args)                    \
    {                                                                                                                          \
        return forward_apply(that, &self::attr, args);                                                                         \
    }                                                                                                                          \
    inline static bool s_attr_reg_##attr = []()                                                                                \
    {                                                                                                                          \
        attributable<void, void>::s_reg_descriptors[std::string(typo::name<self>())][#attr] = {                                \
            nullptr, nullptr, reinterpret_cast<attributable<void, void>::applier_func>(&s_attr_apply_##attr)};                 \
        return true;                                                                                                           \
    }();                                                                                                                       \
                                                                                                                               \
  public:                                                                                                                      \
    type attr(__VA_ARGS__)

/**
 * @def ATTRIBUTE(type, name)
 * @brief ATTRIBUTE_READWRITE 的别名，为最常用场景的快捷写法。
 */
#define ATTRIBUTE(type, attr) ATTRIBUTE_READWRITE(type, attr)

#endif
