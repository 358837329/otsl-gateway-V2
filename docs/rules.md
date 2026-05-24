以下是完整的 `.claude/rules.md` 文件，整合了项目规范、代码风格、测试要求、日志格式、AI 协作准则等所有规则，可直接用于 Claude Code 项目上下文。

````markdown
# OTSL 网关项目开发规则（Claude Code 专用）

本文件定义 Claude Code 在生成、修改、测试 OTSL 网关代码时必须遵守的全部规则。所有规则优先级从高到低排列。

---

## 1. 项目核心约束（不可违反）

- **语言**：C11（不使用 C++ 特性），少量 Python 用于工具脚本。
- **数据库**：SQLite3，所有表使用 `sql/schema.sql` 定义。
- **构建系统**：CMake ≥ 3.10。
- **JSON 解析**：使用 `cJSON`（单文件版或库）。
- **线程模型**：单线程主循环 + 可选异步 I/O（epoll），初期可不加锁。
- **内存限制**：常驻 RAM ≤ 8KB（不含字节码缓存），字节码 LRU 缓存 ≤ 8KB。
- **平台**：Linux (WSL/Ubuntu)，交叉编译友好。

---

## 2. 代码风格与命名

### 2.1 基本风格
- 缩进：4 个空格，禁止 Tab。
- 行宽：不超过 100 字符。
- 大括号：K&R 风格（函数大括号另起一行，控制语句同一行）。
```c
// 函数
int foo(void)
{
    // body
}

// 控制语句
if (cond) {
    // ...
} else {
    // ...
}
````

### 2.2 命名规则

| 类型           | 风格                    | 示例                               |
| :----------- | :-------------------- | :------------------------------- |
| 类型名（typedef） | snake\_case + `_t`    | `mapping_t`, `device_t`          |
| 结构体/联合       | snake\_case           | `struct endpoint_map`            |
| 函数           | snake\_case           | `device_register()`              |
| 全局变量         | `g_` 前缀 + snake\_case | `g_cap_map`                      |
| 静态变量         | `s_` 前缀               | `s_log_level`                    |
| 宏            | 全大写 + 下划线             | `LOG_ERROR`, `MAX_DEVICES`       |
| 枚举值          | 全大写 + 下划线             | `PROTOCOL_ZIGBEE`, `ACCESS_READ` |

### 2.3 注释

- 每个 `.h` 文件顶部有 Doxygen 风格的模块说明。
- 公共函数必须有注释：`@param`, `@return`, `@see`。
- 复杂算法需有行内解释。

### 2.4 文件组织

- `src/` 下每个模块配对 `include/` 中的同名 `.h` 文件。
- 私有函数使用 `static`，并在 `.c` 文件顶部声明。
- 模块间依赖通过头文件引入，禁止循环依赖。

***

## 3. 错误处理

- 所有可能失败的函数返回 `int`：`0` 表示成功，`-1`（或负值）表示通用错误，特定错误码正数。
- 调用者必须检查返回值。
- 错误信息必须通过日志记录（见第 5 节）。
- 使用 `assert()` 检查不可失败的前置条件（如指针非空），仅在 DEBUG 编译有效。

示例：

```c
int db_open(const char *path, sqlite3 **db) {
    int rc = sqlite3_open(path, db);
    if (rc != SQLITE_OK) {
        LOG_E("sqlite3_open failed path=%s rc=%d msg=%s", path, rc, sqlite3_errmsg(*db));
        return -1;
    }
    return 0;
}
```

***

## 4. 测试要求

### 4.1 单元测试

- 每个模块（`cap`, `mapping`, `device`, `db`, `expr`）必须有对应的 `tests/test_<module>.c`。
- 使用 `assert()` 和自定义宏 `TEST_ASSERT(cond, msg)` 进行断言。
- 测试框架：CMake + CTest，无需外部库。
- 每个测试函数命名为 `test_<功能>()`，返回 0 成功，非 0 失败。
- 覆盖率：核心逻辑行覆盖率 ≥ 80%。

### 4.2 集成测试

- 使用 `tests/integration_test.sh` 脚本。
- 启动真实网关进程，通过 CLI 或 HTTP 交互，检查日志和数据库。
- 至少覆盖：设备注册、标准控制、厂商变体控制、上行事件处理。

### 4.3 测试数据

- 所有测试使用独立数据库（如 `test_otsl.db`），避免污染开发数据。
- 测试完成后清理。

### 4.4 运行测试

```bash
mkdir build && cd build
cmake .. -DENABLE_TESTS=ON
make && ctest --output-on-failure
```

***

## 5. 日志规范（AI 故障定位关键）

**重要性：最高，所有代码必须严格遵守。**

### 5.1 日志级别

- `LOG_D` (DEBUG) – 表达式中间值、帧字节内容、缓存命中。
- `LOG_I` (INFO) – 设备注册、控制下发、状态上报。
- `LOG_W` (WARN) – 配置缺失回退、校验失败但可继续。
- `LOG_E` (ERROR) – 数据库损坏、必需配置缺失、驱动初始化失败。

### 5.2 日志格式（一行一条）

```
时间戳 [级别] [模块] [函数名] 文本描述 key1=value1 key2=value2 ...
```

- 时间戳：`YYYY-MM-DD HH:MM:SS.uuu`
- 级别单字符：`D` `I` `W` `E`
- 模块标识：`CAP`, `MAPPING`, `DEVICE`, `RUNTIME`, `DB`, `PROTO_ZB`, `PROTO_UART`, `EXPR`
- 文本描述：小写开头，不换行

### 5.3 必须包含的键值对

| 场景          | 强制字段                                                                 |
| :---------- | :------------------------------------------------------------------- |
| 设备注册        | `device_id`, `manufacturer`, `model`, `protocol`, `profile_id`       |
| 绑定解析（每个cap） | `device_id`, `cap_id`, `pid`, `resolution_source`, `mapping_id`      |
| 属性下行        | `device_id`, `pid`, `value`, `cap_id`, `mapping_id`, `protocol`      |
| 上行事件        | `device_id`, `pid`, `value`, `cap_id`, `mapping_id`, `raw_frame_len` |
| 表达式执行失败     | `mapping_id`, `expr_stage`, `error_reason`                           |
| 数据库错误       | `sql_statement`, `error_code`, `error_message`                       |
| 配置校验失败      | `config_file`, `field_path`, `expected`, `actual`                    |

### 5.4 日志宏定义示例

每个 `.c` 文件开头定义 `MODULE_NAME`，然后：

```c
#include "log.h"
#define MODULE_NAME "RUNTIME"

// 使用时
LOG_I("property set success device_id=%s pid=%s value=%d", dev, pid, value);
```

`log.h` 提供宏：

```c
#define LOG_D(fmt, ...) log_write(LOG_DEBUG,   MODULE_NAME, __func__, fmt, ##__VA_ARGS__)
#define LOG_I(fmt, ...) log_write(LOG_INFO,    MODULE_NAME, __func__, fmt, ##__VA_ARGS__)
#define LOG_W(fmt, ...) log_write(LOG_WARN,    MODULE_NAME, __func__, fmt, ##__VA_ARGS__)
#define LOG_E(fmt, ...) log_write(LOG_ERROR,   MODULE_NAME, __func__, fmt, ##__VA_ARGS__)
```

### 5.5 运行时控制

- 环境变量 `OTSL_LOG_LEVEL`：0=DEBUG,1=INFO,2=WARN,3=ERROR。
- 信号 `SIGUSR1` 动态增加日志级别。
- 日志输出到 `stderr` 和文件 `/var/log/otsl/gateway.log`，文件自动轮转。

***

## 6. 数据库规范

- 所有数据库操作使用 prepared statement。
- 批量写操作使用事务（`BEGIN` / `COMMIT`）。
- 查询结果必须 `sqlite3_finalize` 或 `sqlite3_reset`。
- 数据库文件默认路径：`/data/otsl.db`（可配置）。
- 双文件备份机制：`otsl_active.db` 和 `otsl_backup.db`，启动时选择较新且 CRC 校验通过的。

### 6.1 表结构（由 `sql/schema.sql` 定义）

必须包含以下表：

- `cap`、`cap_id_map`、`template`、`profile`、`mapping`
- `endpoint`、`device_binding`

具体字段参考 OTSL 设计文档。

### 6.2 索引

为以下列创建索引：

- `cap_id_map(pid)`
- `mapping(pid, protocol)`
- `device_binding(device_id, cap_id)`
- `endpoint(device_id)`

***

## 7. 内存与性能优化

- 启动时加载 `cap_id_map` 到哈希表（数组索引或 `uthash`）。
- 加载 `default_mapping` 到二维数组 `g_default_mapping[cap_id][protocol_index]`。
- `device_binding` 仅在设备注册时写入数据库，运行时查询结果缓存于 LRU（最多 64 项）。
- Mapping 字节码缓存：LRU，容量 8KB，超出时淘汰最少使用。
- 避免动态内存频繁分配/释放：使用对象池或栈上缓冲。

***

## 8. 配置校验（V1.6 要求）

所有 JSON 配置文件（caps.json, cap\_id\_map.json, templates/*, profiles/*, mappings/\*）必须：

- 顶层包含 `description` 字段，长度 ≥ 8，非 "TODO", "description" 等占位符。
- Mapping 文件的 description 必须包含所实现 pid 名称（如 "Power"）。
- 同 `(pid, protocol)` 至多一个 `default: true`（云端构建期校验，网关启动时二次检查）。
- Profile 引用的 `mapping_id` 必须在 mapping 池中存在。
- Profile 的 `protocol` 必须与所引用的 mapping 的 `protocol` 一致。

***

## 9. 构建与依赖

### 9.1 CMake 最低要求

```cmake
cmake_minimum_required(VERSION 3.10)
project(otsl-gateway C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
```

### 9.2 查找依赖

```cmake
find_package(SQLite3 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBUUID REQUIRED uuid)
# cJSON 可使用内置源码或 find_package
```

### 9.3 编译选项

```cmake
add_compile_options(-Wall -Wextra -Werror -g -O2)
```

### 9.4 输出目标

- `otsl-gateway`：主程序
- `otsl-cli`：命令行工具
- 单元测试可执行文件：`test_*`

***

## 10. AI 协作准则（Claude Code 专用）

### 10.1 代码生成要求

- 每次生成新代码前，先阅读相关现有文件（使用 `cat` 或 `grep` 确认符号）。
- 避免重复实现已有函数，优先复用 `utils/` 下的公共函数。
- 生成代码后自动生成对应单元测试（`.c` 文件）。
- 如果修改了公共 API，同步更新 `.h` 文件和 `docs/API.md`。

### 10.2 审查与自检

- 提交代码前模拟编译：`cmake --build build`。
- 运行相关单元测试。
- 检查日志格式是否符合第 5 节规范。

### 10.3 回答格式

- 若生成多个文件，按目录列出每个文件的完整路径和内容。
- 若解释设计，提供简洁的伪代码或流程图（Mermaid 可选）。
- 若定位 bug，指出文件行号和原因，并给出修复 patch。

### 10.4 禁止行为

- 不要使用 C++ 编译（.cpp 文件或 `new`/`delete`）。
- 不要引入未在文档中出现的第三方库（除非用户要求）。
- 不要生成超过 500 行的单文件而不拆分模块。
- 不要输出任何 Windows 平台相关代码（路径分隔符、API 等）。

***

## 11. 交付物检查清单

在完成一个 Sprint 或最终交付前，确保：

- `CMakeLists.txt` 能成功生成 Makefile。
- `make` 无错误无警告。
- 所有单元测试通过（`ctest`）。
- 集成测试脚本 `integration_test.sh` 通过。
- 日志输出每行均符合格式要求，可通过 `scripts/check_log_patterns.sh` 验证。
- 数据库表结构与 `schema.sql` 一致，且存在必要的索引。
- `README.md` 包含编译、运行、测试步骤。
- `.claude/context.md` 总结了当前模块的实现状态。

***

## 12. 附录：常用命令速查

```bash
# 构建
mkdir -p build && cd build
cmake .. && make -j$(nproc)

# 运行主程序
./otsl-gateway --db /data/otsl.db

# 运行 CLI
./otsl-cli register --man ORVIBO --model S30Pro --proto zigbee
./otsl-cli set DEV-0001 Power true

# 测试
ctest -V

# 日志分析（示例）
grep "E \[" /var/log/otsl/gateway.log
```

***

**规则版本**：1.0\
**更新日期**：2025-03-21\
**适用范围**：OTSL 网关全量开发

```

将此文件保存为项目根目录下的 `.claude/rules.md`，并在每次与 Claude Code 对话开始时附加提示：“请遵循 `.claude/rules.md` 中的所有规则，特别是第 5 节日志规范。”
```

