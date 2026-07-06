# cc.attributable

运行时属性系统 (Runtime Attribute System) —— 为 C++ 对象提供类型安全、零额外运行时开销的运行时属性访问机制。

## 设计目标

通过字符串键名在运行时动态查询和修改 C++ 对象内部状态，同时保留编译期类型安全和性能优势。

## 主要特性

- **类型安全**：CRTP 模式确保编译期类型检查
- **零运行时开销**：属性访问仅为 O(log M) 的 map 查找
- **线程安全**：使用 `std::atomic` 存储，无锁设计
- **静态注册**：宏展开时自动注册，无需手动初始化
- **可扩展**：通过 `from_chars<T>` / `to_string<T>` 模板特化支持自定义类型

## 快速开始

```cpp
#include <attributable/attributable.h>

class my_class : public attributable<my_class>
{
public:
    ATTRIBUTE_READONLY(int, id);            // 只读属性
    ATTRIBUTE_READWRITE(float, scale);      // 可读写属性
    ATTRIBUTE_CALLABLE(double, add, double a, double b);  // 可调用方法

    double add(double a, double b) { return a + b; }
};

// 使用示例
my_class obj;
obj.set("scale", "1.5");           // 设置属性（字符串 → float）
auto val = obj.get("scale");       // 获取属性（float → 字符串）："1.5"
obj.apply("add", {"3.14", "2.71"}); // 调用方法，返回 "5.85"
```

## 构建

```bash
cmake -B build && cmake --build build
```

## 使用指南

### 1. 只读属性

```cpp
class sensor : public attributable<sensor>
{
public:
    void update() { m_temperature.store(read_sensor(), std::memory_order_relaxed); }
    ATTRIBUTE(double, temperature);
};

sensor s;
s.update();
auto temp = s.get("temperature");  // → "25.5"
```

### 2. 可读写属性

```cpp
class config : public attributable<config>
{
public:
    ATTRIBUTE_READWRITE(int, volume);
    ATTRIBUTE_READWRITE(double, gain);
    ATTRIBUTE_READWRITE(bool, enabled);
};

config c;
c.set("volume", "80");
c.set("gain", "1.5");
c.set("enabled", "yes");       // bool 支持 true/false/yes/no/on/off/1/0
c.set("enabled", "ON");        // 不区分大小写
auto vol = c.get("volume");    // → "80"
```

### 3. 可调用方法

```cpp
class processor : public attributable<processor>
{
public:
    ATTRIBUTE_CALLABLE(void, reset, int mode);
    ATTRIBUTE_CALLABLE(double, multiply, double a, double b);

    void reset(int mode) { /* ... */ }
    double multiply(double a, double b) { return a * b; }
};

processor p;
p.apply("reset", {"1"});
auto result = p.apply("multiply", {"3.5", "2.0"});  // → "7"
```

### 4. 多属性与多态

```cpp
class base : public attributable<base>
{
public:
    ATTRIBUTE_READONLY(int, id);
};

class derived : public attributable<derived, base>
{
public:
    ATTRIBUTE_READWRITE(float, level);
};

// 通过基类指针统一访问
derived d;
attributable_vv* p = &d;
p->set("level", "0.8");
auto lv = p->get("level");  // → "0.8"
```

### 5. 自定义类型的序列化与反序列化

框架通过 `from_chars<T>` / `to_string<T>` 模板函数实现类型与字符串之间的转换。
内建支持 `int`、`float`、`double`、`bool`、`int64_t`、`uint64_t`、`shared_ptr<string>`。

要支持自定义类型，只需对这两个函数进行模板特化。

#### 示例：枚举类型

```cpp
#include <attributable/attributable.h>

enum class color : int { red = 0, green = 1, blue = 2 };

// 在 attributable<void, void> 中特化 from_chars 和 to_string
template <>
color attributable<void, void>::from_chars<color>(std::string_view s)
{
    if (s == "red" || s == "RED")   return color::red;
    if (s == "green" || s == "GREEN") return color::green;
    if (s == "blue" || s == "BLUE")  return color::blue;
    return color::red;  // 默认值
}

template <>
std::string attributable<void, void>::to_string<color>(const color& c)
{
    switch (c) {
        case color::red:   return "red";
        case color::green: return "green";
        case color::blue:  return "blue";
    }
    return "red";
}

class palette : public attributable<palette>
{
public:
    ATTRIBUTE_READWRITE(color, primary);
};

// 使用
palette p;
p.set("primary", "blue");
auto c = p.get("primary");  // → "blue"
```

#### 示例：带状态的设备模式

```cpp
enum class mode : int { standby = 0, running = 1, error = 2 };

template <>
mode attributable<void, void>::from_chars<mode>(std::string_view s)
{
    if (s == "standby")  return mode::standby;
    if (s == "running")  return mode::running;
    if (s == "error")    return mode::error;
    return mode::standby;
}

template <>
std::string attributable<void, void>::to_string<mode>(const mode& m)
{
    switch (m) {
        case mode::standby:  return "standby";
        case mode::running:  return "running";
        case mode::error:    return "error";
    }
    return "standby";
}
```

#### 示例：自定义结构体

自定义结构体要作为属性类型，需满足两个条件：

1. **可平凡复制（Trivially Copyable）**：因为底层存储为 `std::atomic<T>`，
   而 `std::atomic` 要求 `T` 是 trivially copyable 的，否则无法编译。
2. **提供 `from_chars` / `to_string` 特化**：框架通过这两个函数完成
   字符串与类型之间的转换。

> **为什么要求 Trivially Copyable？**
>
> `std::atomic<T>` 的 `load`/`store` 操作需要对 `T` 进行按位拷贝
> （memcpy 级别），这要求 `T` 没有用户定义的拷贝构造函数、移动构造函数、
> 虚函数表指针等非平凡成员。如果结构体包含 `std::string`、`std::vector`
> 等需要堆管理的成员，则不满足此约束，需要用 `std::shared_ptr<T>` 包装
> （需 C++20 的 `std::atomic<std::shared_ptr<T>>` 支持）。

```cpp
struct point {
    double x = 0;
    double y = 0;
};

// 特化 from_chars：字符串 → point
// 框架内部通过 std::string_view 传入字符串，格式为 "x,y"
template <>
point attributable<void, void>::from_chars<point>(std::string_view s)
{
    point p;
    auto comma = s.find(',');
    if (comma != std::string_view::npos) {
        std::from_chars(s.data(), s.data() + comma, p.x);
        std::from_chars(s.data() + comma + 1, s.data() + s.size(), p.y);
    }
    return p;
}

// 特化 to_string：point → 字符串
template <>
std::string attributable<void, void>::to_string<point>(const point& p)
{
    return std::to_string(p.x) + "," + std::to_string(p.y);
}

class renderer : public attributable<renderer>
{
public:
    ATTRIBUTE_READWRITE(point, position);
};

// 使用
renderer r;
r.set("position", "10.5,20.3");
auto pos = r.get("position");  // → "10.500000,20.300000"
```

#### 示例：包含字符串成员的结构体

如果结构体包含 `std::string` 等非 Trivially Copyable 成员，
不能直接用于 `ATTRIBUTE_READWRITE`（`std::atomic` 不接受）。
此时需要用 `std::shared_ptr<T>` 包装（需 C++20）：

```cpp
struct settings {
    std::string name;
    int         level = 0;
};

// 为 shared_ptr<settings> 特化
template <>
std::shared_ptr<settings> attributable<void, void>::from_chars<std::shared_ptr<settings>>(
    std::string_view s)
{
    auto p = std::make_shared<settings>();
    // 简单的 "name:level" 格式解析
    auto colon = s.find(':');
    if (colon != std::string_view::npos) {
        p->name = std::string(s.substr(0, colon));
        std::from_chars(s.data() + colon + 1, s.data() + s.size(), p->level);
    }
    return p;
}

template <>
std::string attributable<void, void>::to_string<std::shared_ptr<settings>>(
    const std::shared_ptr<settings>& p)
{
    return p ? (p->name + ":" + std::to_string(p->level)) : "";
}

class device : public attributable<device>
{
public:
    ATTRIBUTE_READWRITE(std::shared_ptr<settings>, config);
};
```

#### 示例：浮点精度格式化

```cpp
// 自定义 double 的序列化格式（保留 2 位小数）
template <>
std::string attributable<void, void>::to_string<double>(const double& v)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", v);
    return buf;
}

// from_chars<double> 已内建（使用 std::stod），通常无需覆盖
```

#### 自定义类型扩展原理

`ATTRIBUTE_READWRITE(type, name)` 宏展开后生成的 setter 代码等价于：

```cpp
that->set_volume(from_chars<type>(attr));   // 字符串 → 类型
```

getter 代码等价于：

```cpp
return to_string(that->volume());           // 类型 → 字符串
```

因此，只要为自定义类型提供了 `from_chars` / `to_string` 特化，宏就能自动处理
该类型的序列化与反序列化，无需修改框架代码。

#### `from_chars<T>` / `to_string<T>` 参考

| 函数 | 签名 | 说明 |
|---|---|---|
| `from_chars<T>` | `T from_chars(std::string_view s)` | 字符串 → 类型值（反序列化） |
| `to_string<T>` | `std::string to_string(const T& v)` | 类型值 → 字符串（序列化） |

内建实现：

| 类型 | `from_chars` | `to_string` |
|---|---|---|
| `int`, `int64_t`, `uint64_t` 等整数 | `std::from_chars` | `std::to_string` |
| `float`, `double` | `std::stod` | `std::to_string` |
| `bool` | 支持 `true/false/yes/no/on/off/0/1` 及数值 | `"true"` / `"false"` |
| `shared_ptr<string>` | 包装构造 | 解引用返回 |

#### 类型约束一览

| 存储方式 | 宏 | 类型要求 |
|---|---|---|
| `std::atomic<T>` | `ATTRIBUTE` / `ATTRIBUTE_READWRITE` | `T` 必须 Trivially Copyable |
| `std::atomic<shared_ptr<T>>` | 同上，但类型为 `shared_ptr<T>` | 需 C++20，`T` 可为任意类型 |
| 无存储（方法转发） | `ATTRIBUTE_CALLABLE` | 参数/返回类型需支持 `from_chars`/`to_string` |

## API 参考

### 宏定义

| 宏 | 说明 |
|---|---|
| `ATTRIBUTE(type, attr)` | 声明只读属性（等价于 `ATTRIBUTE_READONLY`） |
| `ATTRIBUTE_READONLY(type, attr)` | 声明只读属性 |
| `ATTRIBUTE_READWRITE(type, attr)` | 声明可读写属性 |
| `ATTRIBUTE_CALLABLE(type, attr, ...)` | 将成员方法暴露为可调用命令 |

### 基类接口

| 方法 | 说明 |
|---|---|
| `get(name)` | 获取属性值（返回 `std::optional<std::string>`，属性不存在或类无属性时返回 `nullopt`） |
| `set(name, value)` | 设置属性值（属性不存在或类无属性时静默忽略） |
| `apply(name, args)` | 调用方法（返回 `std::optional<std::string>`，方法不存在或类无属性时返回 `nullopt`） |
| `descriptors()` | 返回属性注册表的只读视图（`map<attr_name, descriptor>`，同一类型所有实例共享同一地址；无属性时返回 `nullptr`） |
| `attributable_vv::descriptors(classname)` | 静态方法，按类名查询全局注册表，返回对应类的属性映射或 `nullptr` |

## 编码规范

- C++ 源文件及头文件通过 `.clang-format` 统一格式化
- 遵循 LLVM 风格，缩进 4 空格，不使用 Tab
- 函数/控制语句单行时允许紧凑写法
- 所有包含语句按字母排序

## 格式化命令

```bash
clang-format -i include/attributable/attributable.h
```

## 注意事项

- 属性存储使用 `std::atomic`，保证跨线程可见性
- 静态注册表在程序启动前完成初始化
- 不支持 `std::string` 直接作为属性类型（非 TriviallyCopyable，无法用于 `std::atomic`），需使用 `std::shared_ptr<std::string>` 包装
- 跨 DLL/动态库边界使用时，确保属性定义和使用在同一链接范围内
- `get/set/apply` 内部将 `void*` 参数签名的函数指针 `reinterpret_cast` 回 `derived*` 原始签名后再调用，调用行为标准合规；存储时的函数指针类型转换仍为 implementation-defined（x86/x64/ARM 等主流平台均安全）
- 空类（无任何宏声明）的 `descriptors()` 返回 `nullptr`，`get/set/apply` 对其调用会安全地返回 `nullopt` 或静默忽略