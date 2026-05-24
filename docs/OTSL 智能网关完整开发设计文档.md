# OTSL 智能网关完整开发设计文档

> **版本**: 2.0  
> **最后更新**: 2026-05-24  
> **适用项目**: 欧瑞博 OT 系列网关（MixPad/网关）  
> **基于架构**: 方案一（分层单体）+ 本地/家庭设备管理分离 + 云端孵化 + 跨网关本地互联/云端转发

---

## 1. 文档概述

本文档整合了 OTSL 物模型引擎与智能网关业务系统的完整设计，涵盖：

- 物模型原子能力定义与无代码协议转换
- 本地设备管理（本网关直连设备）
- 家庭设备管理（其他网关设备状态缓存）
- 跨网关控制（本地互联优先，云端转发兜底）
- 业务层（场景管理、自动化执行、安防中心）
- MQTT 云端通信接口
- 数据库设计与持久化策略
- 部署与测试方案

适用于嵌入式 Linux/RTOS 环境下的 C++17 开发。

---

## 2. 总体架构

### 2.1 架构分层图

```text
┌─────────────────────────────────────────────────────────────────┐
│                    业务层 (Business Layer)                       │
│  ┌───────────┐ ┌────────────┐ ┌─────────────┐ ┌─────────────┐  │
│  │ 场景管理  │ │自动化引擎  │ │跨网关控制   │ │ 安防中心    │  │
│  │(规则同步) │ │(云端执行)  │ │(本地互联+云)│ │(模式管理)   │  │
│  └───────────┘ └────────────┘ └─────────────┘ └─────────────┘  │
└───────────────────────────────┬─────────────────────────────────┘
┌───────────────────────────────▼─────────────────────────────────┐
│                     编排层 (Orchestration)                       │
│  PropertyHandler, EventDispatcher, CloudSyncManager             │
└───────────────────────────────┬─────────────────────────────────┘
┌───────────────────────────────▼─────────────────────────────────┐
│                设备管理层 (Device Management)                    │
│  ┌─────────────────────┐  ┌──────────────────────────────────┐ │
│  │ LocalDeviceManager  │  │ HomeDeviceManager                │ │
│  │ (本网关直连设备)     │  │ (家庭内其他网关设备)              │ │
│  └─────────────────────┘  └──────────────────────────────────┘ │
│  SQLite DB (devices, device_states, pending_sync,              │
│            home_devices, home_device_states)                   │
└───────────────────────────────┬─────────────────────────────────┘
┌───────────────────────────────▼─────────────────────────────────┐
│              核心模型层 (OTSL Core)                              │
│  CapIdMap, MappingPool, ExpressionExecutor, FrameBuilder等      │
└───────────────────────────────┬─────────────────────────────────┘
┌───────────────────────────────▼─────────────────────────────────┐
│              协议适配层 (Protocol Adapters)                      │
│  ZigBee, UART, (MQTT Client – 云端通信)                         │
└─────────────────────────────────────────────────────────────────┘
```

### 2.2 模块职责表

| 模块 | 职责 | 输入 | 输出 |
|------|------|------|------|
| **LocalDeviceManager** | 本网关设备全生命周期管理（孵化、状态、离在线、待同步队列） | 设备上报、云端孵化响应、本地控制 | 持久化数据、下行帧构建请求 |
| **HomeDeviceManager** | 家庭内其他网关设备状态缓存（持久化） | MQTT 状态广播、云端全量同步 | 设备状态查询、归属网关信息 |
| **DeviceQueryService** | 统一设备查询门面 | device_id, pid | 设备信息/状态（自动路由） |
| **PropertyHandler** | 属性设置编排 | APP/云端请求、本地业务请求 | 调用 OTSL 生成下行帧、更新本地状态 |
| **EventDispatcher** | 设备事件分发 | 协议适配层上报的解析事件 | 更新状态、触发本地绑定、通知云端 |
| **CloudSyncManager** | 离网缓存同步 | 网络状态变化、pending 队列 | 上报变更到云端 |
| **CrossGatewayController** | 跨网关控制（本地互联+云端转发） | 控制请求（本地或远程） | 转发到目标网关执行 |
| **OTSL Core** | 物模型映射、表达式执行、帧构建/解析 | pid, value, Mapping | 协议帧 / 业务事件 |
| **安防中心** | 安防模式管理、告警过滤 | 设备事件、模式变更 | 告警上报、模式同步 |
| **场景管理** | 场景定义同步与执行 | 云端场景列表 | 批量设备控制 |

---

## 3. OTSL 物模型引擎详细设计

### 3.1 核心概念

- **原子能力（Capability）**：最小的设备功能单元，由 `pid`（字符串标识）和 `cap_id`（uint16）唯一标识。定义在 `caps.json` 中。
- **模板（Template）**：设备品类的原子能力组合，如 `light_dimmable` 包含 `Power` + `Brightness`。
- **Profile**：具体厂商型号的配置，可覆盖模板中的部分能力映射或参数。
- **Mapping**：协议转换规则，将业务 `pid` + `value` 转换为 ZigBee/UART 帧，或解析上行报文为业务事件。
- **表达式（Expression）**：用于值转换、帧构建的微型语言，支持三元运算、算术、位操作、映射等。

### 3.2 配置文件规范（符合文档 V1.6）

所有 JSON 配置文件必须包含顶层 `description` 字段，长度 ≥ 8 字符，不能为占位符。

#### 3.2.1 全局原子能力池 `caps.json`

```json
{
  "description": "OTSL全局原子能力池：定义所有跨品类可复用的最小能力单元（Cap）的元数据，包括pid、数据类型、范围、单位、读写权限等；Template/Profile/Mapping均通过pid引用此处定义。",
  "schema_version": "1.6",
  "capabilities": [
    {"pid": "Power", "type": "property", "access": "rw", "data_type": "bool", "desc_i18n": "cap.power"},
    {"pid": "Brightness", "type": "property", "access": "rw", "data_type": "uint8", "range": {"min": 1, "max": 100}, "unit": "%", "desc_i18n": "cap.brightness"},
    ...
  ]
}
```

#### 3.2.2 pid ↔ cap_id 映射表 `cap_id_map.json`

```json
{
  "description": "pid ↔ cap_id 双向映射表：字符串 pid 与 uint16 cap_id 一一对应。MCU 端 UART 帧使用 cap_id 索引，网关 RAM 内部索引使用 cap_id，云端/APP 通信只用 pid。已发布条目永不变更。",
  "schema_version": "1.0",
  "map": [
    {"pid": "Power", "cap_id": 1},
    {"pid": "Brightness", "cap_id": 2},
    ...
  ]
}
```

#### 3.2.3 模板示例 `templates/light_cct.json`

```json
{
  "description": "色温灯品类模板：适用于支持冷暖白调节的灯具（CCT），包含Power/Brightness/ColorTemp.",
  "template_id": "ORV.LIGHT.CCT",
  "category": "Light",
  "endpoints": [{"ep": 1, "type": "Light", "sub_category": "Light", "caps": ["Power", "Brightness", "ColorTemp"]}]
}
```

#### 3.2.4 Profile 示例 `profiles/orv_light_cct_s30pro.json`

```json
{
  "description": "欧瑞博色温灯 S30Pro：基于 ORV.LIGHT.CCT 模板，ZigBee 标准协议，色温范围 2700K~6500K，无需 mapping 覆盖。",
  "profile_id": "ORV.LIGHT.CCT.S30Pro",
  "based_on": "ORV.LIGHT.CCT",
  "model": "S30Pro",
  "manufacturer": "ORVIBO",
  "protocol": "zigbee",
  "overrides": {"ep1.ColorTemp.range": {"min": 2700, "max": 6500}}
}
```

#### 3.2.5 Mapping 示例 `mappings/zigbee/power_std.json`

```json
{
  "description": "标准 ZigBee OnOff cluster (0x0006) 实现 Power 能力：下行 0x01=开/0x00=关；上行属性 0x0000 直读。",
  "mapping_id": "MAP.Power.ZB.Std",
  "pid": "Power",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0x0006", "set": {"cmd_expr": "value?0x01:0x00", "payload": []}},
  "uplink": {"cluster": "0x0006", "attr": "0x0000", "data_type": "bool", "transform": "raw"}
}
```

### 3.3 内存优化与常量定义

- **cap_id 分段**（遵循文档）：
  - `0x0001-0x00FF`：通用能力
  - `0x0100-0x0FFF`：行业能力
  - `0x1000-0x7FFF`：厂商扩展
  - `0x8000-0xFFFF`：私有/调试

- **Flash 布局**：
  - `cap_id_map.bin` (~1KB)
  - `caps.bin` (~10KB)
  - `mappings.bin` (~20KB)
  - `templates/profiles` 按需加载

- **RAM 常驻** (<7KB)：
  - `CapIdMap` 使用 `std::array<pid_t, 512>` 下标直接索引 cap_id，反向查找用另一数组
  - `DefaultMappingTable`：二维数组 `[MAX_CAP_ID][2]`（协议枚举），存储 mapping 索引
  - `ProfileBindings`：当前使用的 Profile 引用
  - `EndpointMap`：最多 100 设备，每个约 32 字节

- **LRU 字节码缓存** (8KB)：缓存解析后的 Mapping 字节码，避免重复解析 JSON。

### 3.4 核心数据结构（C++）

```cpp
// otsl_types.h
namespace otsl {

using cap_id_t = uint16_t;
using pid_t = std::string;
using mapping_id_t = std::string;

enum class Protocol : uint8_t { ZIGBEE = 0, UART = 1 };

struct CapabilityMetadata {
    pid_t pid;
    std::string type;      // "property", "event", "command"
    std::string access;    // "r", "rw"
    std::string data_type;
    // 其他字段（range, unit 等）使用 nlohmann::json 存储扩展
    nlohmann::json extra;
};

class CapIdMap {
public:
    bool loadFromFile(const std::string& path);
    cap_id_t pidToCapId(const pid_t& pid) const;
    pid_t capIdToPid(cap_id_t cid) const;
private:
    std::unordered_map<pid_t, cap_id_t> pid_to_id_;
    std::array<pid_t, 512> id_to_pid_;  // 索引为 cap_id
};

struct Mapping {
    mapping_id_t id;
    pid_t pid;
    Protocol protocol;
    bool is_default;
    nlohmann::json downlink;   // 原始 JSON，执行时解析为字节码
    nlohmann::json uplink;
    // 字节码缓存（由执行引擎填充）
    std::vector<uint8_t> bytecode;
};

// ep_map_entry_t 定义（与文档一致）
struct cap_mapping_bind_t {
    cap_id_t cap_id;
    uint8_t mapping_idx;   // 指向 MappingPool 中的索引
};

struct ep_map_entry_t {
    char device_id[16];
    uint16_t zb_short_addr;
    uint64_t ieee_addr;
    uint8_t endpoint;
    uint16_t profile_ref;
    uint8_t protocol;
    uint8_t n_bindings;
    cap_mapping_bind_t bindings[];  // 柔性数组，非默认绑定
};

} // namespace otsl
```

### 3.5 表达式执行器（ExpressionExecutor）

支持以下语法（可扩展）：

| 语法 | 示例 | 说明 |
|------|------|------|
| 三元运算 | `value ? 0x01 : 0x00` | 条件表达式 |
| 算术运算 | `value * 100 / 254` | + - * / |
| 函数调用 | `round(value * 2)` | 内置函数 |
| 位操作 | `(value >> 8) & 0xFF` | 位运算 |
| 数组/对象映射 | `{open:0, close:1}[value]` | 枚举映射 |
| 自定义函数 | `low(value)`, `high(value)` | 取高低字节 |

执行器设计为**栈式虚拟机**，预先将表达式编译为字节码，运行时高效求值，不分配动态内存（使用栈上缓冲区）。

### 3.6 解析优先级（resolve_mapping）

1. **Profile 显式绑定**：`Profile.cap_mappings[pid].mapping_id`（最高优先级）
2. **Template 默认绑定**：`Template.cap_mappings[pid].mapping_id`
3. **全局默认表**：`MappingPool` 中 `(pid, protocol, default=true)`
4. 不命中 → 错误，上报云端

设备级绑定存储在 `ep_map_entry_t.bindings` 中，仅存储非默认映射。

### 3.7 下行帧构建流程

```cpp
class ZigBeeBuilder {
public:
    std::vector<uint8_t> build(const Mapping* mapping,
                               const ep_map_entry_t* ep,
                               const nlohmann::json& value);
private:
    std::vector<uint8_t> buildOnOff(const nlohmann::json& downlink, const nlohmann::json& value);
    std::vector<uint8_t> buildLevelControl(...);
    // ...
};
```

UART 帧构建类似，但使用 `frame_expr` 表达式生成整个帧（包含帧头、cap_id、校验等）。

### 3.8 上行解析流程

```cpp
class UplinkParser {
public:
    // 解析原始报文，返回 (device_id, pid, value, ep)
    bool parse(const std::vector<uint8_t>& raw_frame,
               Protocol proto,
               std::string& out_device_id,
               std::string& out_pid,
               nlohmann::json& out_value,
               uint8_t& out_ep);
};
```

---

## 4. 数据库设计（SQLite）

数据库文件路径: `/var/lib/otsl/device_state.db`

### 4.1 本地设备表（本网关直连）

```sql
-- 本机设备基础信息
CREATE TABLE devices (
    device_id       TEXT PRIMARY KEY,
    product_key     TEXT NOT NULL,
    profile_id      TEXT,
    protocol        TEXT NOT NULL,      -- 'zigbee', 'uart'
    endpoint        INTEGER DEFAULT 1,
    fw_version      TEXT,
    online          INTEGER DEFAULT 0,
    last_seen       INTEGER,            -- Unix timestamp (秒)
    created_at      INTEGER DEFAULT (strftime('%s','now')),
    updated_at      INTEGER DEFAULT (strftime('%s','now'))
);

-- 本机设备全量状态（每个能力最新值）
CREATE TABLE device_states (
    device_id       TEXT NOT NULL,
    pid             TEXT NOT NULL,
    value           TEXT NOT NULL,      -- JSON 字符串
    updated_at      INTEGER NOT NULL,
    PRIMARY KEY (device_id, pid),
    FOREIGN KEY (device_id) REFERENCES devices(device_id) ON DELETE CASCADE
);

-- 待同步变更日志（离线缓存）
CREATE TABLE pending_sync_changes (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    device_id       TEXT NOT NULL,
    pid             TEXT,
    operation       TEXT NOT NULL,       -- 'set', 'online', 'offline'
    value           TEXT,
    timestamp       INTEGER NOT NULL,    -- Unix 毫秒
    synced          INTEGER DEFAULT 0,
    FOREIGN KEY (device_id) REFERENCES devices(device_id) ON DELETE CASCADE
);
CREATE INDEX idx_pending_sync_synced ON pending_sync_changes(synced);
CREATE INDEX idx_pending_sync_device ON pending_sync_changes(device_id);
```

### 4.2 家庭设备表（其他网关）

```sql
-- 家庭内其他网关设备基础信息
CREATE TABLE home_devices (
    device_id       TEXT PRIMARY KEY,
    gateway_id      TEXT NOT NULL,       -- 归属网关ID
    product_key     TEXT,
    profile_id      TEXT,
    protocol        TEXT,
    online          INTEGER DEFAULT 0,
    last_seen       INTEGER,
    last_updated    INTEGER NOT NULL     -- 毫秒时间戳
);

-- 家庭设备全量状态
CREATE TABLE home_device_states (
    device_id       TEXT NOT NULL,
    pid             TEXT NOT NULL,
    value           TEXT NOT NULL,
    updated_at      INTEGER NOT NULL,
    PRIMARY KEY (device_id, pid),
    FOREIGN KEY (device_id) REFERENCES home_devices(device_id) ON DELETE CASCADE
);
CREATE INDEX idx_home_devices_gateway ON home_devices(gateway_id);
CREATE INDEX idx_home_states_device ON home_device_states(device_id);
```

### 4.3 场景表（本地缓存）

```sql
CREATE TABLE scenes (
    scene_id        TEXT PRIMARY KEY,
    name            TEXT NOT NULL,
    actions         TEXT NOT NULL,       -- JSON 数组
    version         INTEGER DEFAULT 1,
    updated_at      INTEGER
);
```

### 4.4 安防模式表

```sql
CREATE TABLE security_settings (
    key             TEXT PRIMARY KEY,
    value           TEXT NOT NULL
);
-- 示例数据: ('mode', 'disarm')
```

---

## 5. 模块详细设计

### 5.1 LocalDeviceManager

#### 5.1.1 类图

```cpp
namespace otsl::local {

struct DeviceInfo {
    std::string device_id;
    std::string product_key;
    std::string profile_id;
    std::string protocol;
    int endpoint = 1;
    std::string fw_version;
    bool online = false;
    int64_t last_seen = 0;
    int64_t created_at = 0;
    int64_t updated_at = 0;
};

using StateMap = std::unordered_map<std::string, std::string>;

class LocalDeviceManager {
public:
    static LocalDeviceManager& getInstance();
    bool init(const std::string& db_path, SyncCallback sync_cb);
    
    // 设备孵化
    bool addDevice(const DeviceInfo& info, const StateMap& initial_states);
    
    // 状态更新
    bool updateState(const std::string& device_id, const std::string& pid,
                     const std::string& value_json, bool record_pending);
    
    // 离在线
    bool setOnline(const std::string& device_id, bool online, bool record_pending);
    
    // 查询
    bool hasDevice(const std::string& device_id) const;
    std::optional<DeviceInfo> getDeviceInfo(const std::string& device_id) const;
    std::optional<std::string> getDeviceState(const std::string& device_id, const std::string& pid) const;
    StateMap getAllStates(const std::string& device_id) const;
    std::vector<std::string> getAllDeviceIds() const;
    
    // 待同步队列管理
    struct PendingChange {
        int64_t id;
        std::string device_id;
        std::string pid;
        std::string operation;
        std::string value;
        int64_t timestamp;
    };
    std::vector<PendingChange> getPendingChanges(int limit);
    bool markChangesSynced(const std::vector<int64_t>& ids);
    void syncAllPending();
    
    // 离线孵化暂存
    struct PendingDiscovery {
        std::string modelid;
        std::string mac;
        std::string vendor;
        std::string short_addr;
        std::string protocol;
        int64_t timestamp;
    };
    void addPendingDiscovery(const PendingDiscovery& disc);
    void processPendingDiscoveries();
    
private:
    struct Impl;
    std::unique_ptr<Impl> pImpl_;
};

} // namespace
```

#### 5.1.2 核心流程

- **孵化**：`addDevice` → 写入 `devices` 表、`device_states` 表，插入内存 map。
- **状态更新**：更新内存 → SQLite 事务（更新 `device_states`，若 `record_pending` 则插入 `pending_sync_changes`）。
- **待同步**：`syncAllPending` 调用外部回调，成功后 `markChangesSynced` 删除已同步记录。

### 5.2 HomeDeviceManager

#### 5.2.1 类图

```cpp
namespace otsl::home {

struct HomeDeviceInfo {
    std::string device_id;
    std::string gateway_id;
    std::string product_key;
    std::string profile_id;
    std::string protocol;
    bool online = false;
    int64_t last_seen = 0;      // 秒
    int64_t last_updated = 0;   // 毫秒
};

using HomeStateMap = std::unordered_map<std::string, std::string>;

class HomeDeviceManager {
public:
    static HomeDeviceManager& getInstance();
    bool init(const std::string& db_path);
    
    void updateDeviceInfo(const HomeDeviceInfo& info);
    void updateDeviceState(const std::string& device_id, const std::string& pid,
                           const std::string& value_json, int64_t timestamp_ms);
    void updateDeviceFullState(const std::string& device_id, const HomeStateMap& states,
                               const HomeDeviceInfo& info);
    void removeDevice(const std::string& device_id);
    
    std::optional<HomeDeviceInfo> getDeviceInfo(const std::string& device_id) const;
    std::optional<std::string> getDeviceState(const std::string& device_id, const std::string& pid) const;
    HomeStateMap getAllStates(const std::string& device_id) const;
    std::vector<std::string> getAllDeviceIds() const;
    
    void cleanupStaleDevices(int64_t max_age_seconds);
    
private:
    struct Impl;
    std::unique_ptr<Impl> pImpl_;
};

} // namespace
```

#### 5.2.2 持久化策略

- 所有写操作先更新内存，再写入数据库（使用事务）。
- 启动时加载全部 `home_devices` 和 `home_device_states` 到内存。
- 删除操作级联清除状态。

### 5.3 DeviceQueryService（统一查询门面）

```cpp
namespace otsl {

class DeviceQueryService {
public:
    static DeviceQueryService& getInstance();
    
    // 查询设备基础信息（自动判断本地/家庭）
    std::optional<local::DeviceInfo> getLocalDeviceInfo(const std::string& device_id) const;
    std::optional<home::HomeDeviceInfo> getDeviceInfo(const std::string& device_id) const;
    
    // 查询设备状态
    std::optional<std::string> getDeviceState(const std::string& device_id, const std::string& pid) const;
    std::optional<home::HomeStateMap> getAllDeviceStates(const std::string& device_id) const;
    
    // 获取所有设备 ID（本地 + 家庭）
    std::vector<std::string> getAllDeviceIds() const;
    
private:
    bool isLocal(const std::string& device_id) const;
};

} // namespace
```

### 5.4 CrossGatewayController

#### 5.4.1 类图

```cpp
namespace otsl::cross {

struct ControlRequest {
    std::string target_device_id;
    std::string pid;
    nlohmann::json value;
    std::string source_gateway_id;
    std::string request_id;
};

class CrossGatewayController {
public:
    static CrossGatewayController& getInstance();
    
    void init(const std::string& local_gateway_id, const std::string& local_ip, int http_port);
    
    // 控制其他网关的设备（由业务层调用）
    bool controlRemoteDevice(const std::string& target_device_id,
                             const std::string& pid,
                             const nlohmann::json& value,
                             std::string& out_error);
    
    // 本地 HTTP API 处理（供其他网关调用）
    void setupHttpApi(httplib::Server& svr);
    
    // 接收云端转发的控制请求（MQTT 回调）
    void onCloudForwardRequest(const ControlRequest& req);
    
private:
    bool tryLocalControl(const std::string& gateway_ip, const ControlRequest& req, int timeout_ms);
    void fallbackToCloud(const ControlRequest& req);
    std::string getGatewayIp(const std::string& gateway_id);
    std::string getGatewayIdByDevice(const std::string& device_id);
};

} // namespace
```

#### 5.4.2 本地互联 API

- **路径**: `POST /api/v1/gateway/control`
- **请求体**:
```json
{
  "target_device_id": "light_bedroom",
  "pid": "Power",
  "value": true,
  "source_gateway_id": "GW_LIVING",
  "request_id": "uuid"
}
```
- **响应**:
```json
{"code":0, "message":"success", "result": {"success": true}}
```

### 5.5 业务层模块

#### 5.5.1 SceneManager

```cpp
class SceneManager {
public:
    void syncScenes(const nlohmann::json& scene_list); // 从 MQTT 接收
    bool executeScene(const std::string& scene_id);    // 本地执行
private:
    std::unordered_map<std::string, Scene> scenes_;
};
```

#### 5.5.2 自动化引擎（云端执行）

网关仅订阅 `v1/{gw}/down/action/execute`，收到后调用 `PropertyHandler::setProperty`。

#### 5.5.3 安防中心（SecurityCenter）

```cpp
class SecurityCenter {
public:
    void setMode(const std::string& mode); // disarm/stay/away/sleep
    std::string getMode() const;
    bool shouldReportAlarm(const std::string& sensor_type, const nlohmann::json& value) const;
    void onAlarmEvent(const std::string& device_id, const std::string& pid, const nlohmann::json& value);
private:
    std::string current_mode_;
    void syncModeToCloud();
    void syncModeFromCloud(const std::string& mode);
};
```

### 5.6 CloudSyncManager

负责网关与云端之间的状态同步（实时上报 + 离线队列重放）。

```cpp
class CloudSyncManager {
public:
    static CloudSyncManager& getInstance();
    void start();   // 启动同步线程
    void stop();
    void setCloudConnected(bool connected);
    bool isConnected() const;
    void syncPendingIfNeeded();  // 手动触发
    
private:
    void syncLoop();
    bool reportChange(const LocalDeviceManager::PendingChange& change);
    std::atomic<bool> connected_{false};
    std::atomic<bool> running_{false};
    std::thread sync_thread_;
};
```

同步线程逻辑：
- 当 `connected_` 为 true 时，从 `LocalDeviceManager::getPendingChanges` 拉取未同步记录。
- 逐条上报云端（MQTT 或 HTTP），成功后调用 `markChangesSynced`。
- 失败则中断，等待下次循环重试。

---

## 6. 关键流程时序图

### 6.1 设备孵化（在线）

```mermaid
sequenceDiagram
    participant GW as 网关
    participant MQTT as MQTT Broker
    participant Cloud as 云端
    participant LDM as LocalDeviceManager
    participant DB as SQLite

    GW->>GW: 检测新设备 (ZigBee/UART)
    GW->>MQTT: publish device.discover
    MQTT->>Cloud: 转发
    Cloud->>Cloud: 根据 modelid 生成 device_id
    Cloud->>MQTT: publish device.create
    MQTT->>GW: 接收孵化响应
    GW->>LDM: addDevice(device_info, initial_states)
    LDM->>DB: 写入 devices, device_states
    LDM-->>GW: 成功
    GW->>MQTT: publish device.created
```

### 6.2 本设备状态上报（上行）

```mermaid
sequenceDiagram
    participant Dev as 设备
    participant Adapter as 协议适配层
    participant Parser as UplinkParser
    participant ED as EventDispatcher
    participant LDM as LocalDeviceManager
    participant DB as SQLite
    participant CSM as CloudSyncManager
    participant MQTT as MQTT

    Dev->>Adapter: 原始帧
    Adapter->>Parser: 解析为 (device_id, pid, value)
    Parser->>ED: on_device_report
    ED->>LDM: updateState(device_id, pid, value, record_pending=!cloud_connected)
    LDM->>DB: 更新 device_states + 可能插入 pending
    LDM-->>ED: ok
    ED->>CSM: 通知同步（若在线立即上报）
    CSM->>MQTT: publish device.state
    ED->>ED: 检查本地绑定（按键→继电器）
```

### 6.3 跨网关控制（本地互联优先）

```mermaid
sequenceDiagram
    participant App as 本地APP
    participant CGC as CrossGatewayController
    participant HomeMgr as HomeDeviceManager
    participant GW_B as 网关B (HTTP)
    participant Cloud as 云端

    App->>CGC: controlRemoteDevice(device_id, pid, value)
    CGC->>HomeMgr: getDeviceInfo(device_id) → gateway_id, ip
    alt 缓存有目标网关IP
        CGC->>GW_B: HTTP POST /api/v1/gateway/control
        GW_B-->>CGC: 200 OK
    else 本地失败
        CGC->>Cloud: MQTT publish crossgateway.request
        Cloud->>GW_B: MQTT forward
        GW_B->>Cloud: response
        Cloud->>CGC: response
    end
    CGC-->>App: 控制结果
```

### 6.4 家庭设备状态同步（MQTT广播）

```mermaid
sequenceDiagram
    participant GW_B as 网关B (设备归属)
    participant MQTT as MQTT
    participant GW_A as 网关A
    participant HDM as HomeDeviceManager (A)
    participant DB as SQLite (A)

    GW_B->>MQTT: publish device.state (device_id, pid, value)
    MQTT->>GW_A: 广播
    GW_A->>HDM: updateDeviceState(device_id, pid, value, timestamp)
    HDM->>DB: REPLACE INTO home_device_states
    HDM->>HDM: 更新内存缓存
```

---

## 7. MQTT 接口定义

### 7.1 Topic 规范

所有 Topic 格式: `v1/{gateway_id}/{direction}/{type}`

- `gateway_id`: 网关唯一标识（云端分配）
- `direction`: `up`（上行，网关→云端）或 `down`（下行，云端→网关）
- `type`: 具体消息类型

### 7.2 上行消息（网关→云端）

| Topic | Payload 示例 | 说明 |
|-------|--------------|------|
| `v1/{gw}/up/device/discover` | `{"modelid":"...","mac":"...","vendor":"...","short_addr":"0x1234","protocol":"zigbee"}` | 新设备发现 |
| `v1/{gw}/up/device/state` | `{"device_id":"xxx","pid":"Power","value":true,"timestamp":1699123456789}` | 设备状态变化 |
| `v1/{gw}/up/device/online` | `{"device_id":"xxx","online":true,"timestamp":...}` | 设备上下线 |
| `v1/{gw}/up/alarm` | `{"device_id":"xxx","type":"contact","value":"open","mode":"away"}` | 安防告警 |
| `v1/{gw}/up/action/result` | `{"request_id":"uuid","code":0,"result":{}}` | 动作执行结果 |
| `v1/{gw}/up/state/sync/request` | `{}` | 请求全量家庭设备状态 |

### 7.3 下行消息（云端→网关）

| Topic | Payload 示例 | 说明 |
|-------|--------------|------|
| `v1/{gw}/down/device/create` | `{"device_id":"...","product_key":"...","profile_id":"...","fw_version":"..."}` | 孵化响应 |
| `v1/{gw}/down/property/set` | `{"device_id":"xxx","pid":"Power","value":true,"request_id":"uuid"}` | 属性设置（云端控制/自动化） |
| `v1/{gw}/down/scene/sync` | `{"scenes":[{"scene_id":"goodnight","name":"晚安","actions":[...]}]}` | 场景同步 |
| `v1/{gw}/down/security/mode` | `{"mode":"away"}` | 安防模式同步 |
| `v1/{gw}/down/crossgateway/request` | `{"target_device_id":"xxx","pid":"Power","value":true,"request_id":"uuid","source_gw":"GW_A"}` | 跨网关转发请求 |
| `v1/{gw}/down/state/sync/response` | `{"devices":[{"device_id":"...","gateway_id":"...","states":{...}}]}` | 全量状态同步响应 |
| `v1/{gw}/down/device/removed` | `{"device_id":"xxx"}` | 设备被删除 |

---

## 8. 目录结构

```text
otsl-gateway/
├── CMakeLists.txt
├── configs/                         # OTSL 配置文件
│   ├── caps.json
│   ├── cap_id_map.json
│   ├── templates/
│   ├── profiles/
│   └── mappings/
├── src/
│   ├── main.cpp
│   ├── otsl/                        # 物模型核心
│   │   ├── include/
│   │   │   ├── otsl_types.h
│   │   │   ├── cap_id_map.h
│   │   │   ├── mapping_pool.h
│   │   │   ├── expression_executor.h
│   │   │   ├── zigbee_builder.h
│   │   │   ├── uart_builder.h
│   │   │   ├── uplink_parser.h
│   │   │   └── otsl_engine.h
│   │   └── src/
│   │       ├── cap_id_map.cpp
│   │       ├── mapping_pool.cpp
│   │       ├── expression_executor.cpp
│   │       ├── zigbee_builder.cpp
│   │       ├── uart_builder.cpp
│   │       ├── uplink_parser.cpp
│   │       └── otsl_engine.cpp
│   ├── local_device_manager/        # 本地设备管理
│   │   ├── include/
│   │   │   ├── local_device_types.h
│   │   │   ├── local_device_db.h
│   │   │   └── local_device_manager.h
│   │   └── src/
│   │       ├── local_device_db.cpp
│   │       ├── local_device_manager.cpp
│   │       └── pending_sync_compressor.cpp
│   ├── home_device_manager/         # 家庭设备管理
│   │   ├── include/
│   │   │   ├── home_device_types.h
│   │   │   └── home_device_manager.h
│   │   └── src/
│   │       ├── home_device_manager.cpp
│   │       └── home_device_db.cpp
│   ├── device_query_service/        # 统一查询门面
│   │   ├── include/device_query_service.h
│   │   └── src/device_query_service.cpp
│   ├── orchestration/               # 编排层
│   │   ├── include/
│   │   │   ├── property_handler.h
│   │   │   ├── event_dispatcher.h
│   │   │   └── cloud_sync_manager.h
│   │   └── src/
│   │       ├── property_handler.cpp
│   │       ├── event_dispatcher.cpp
│   │       └── cloud_sync_manager.cpp
│   ├── business/                    # 业务层
│   │   ├── include/
│   │   │   ├── scene_manager.h
│   │   │   ├── cross_gateway_controller.h
│   │   │   ├── security_center.h
│   │   │   └── action_executor.h
│   │   └── src/
│   │       ├── scene_manager.cpp
│   │       ├── cross_gateway_controller.cpp
│   │       ├── security_center.cpp
│   │       └── action_executor.cpp
│   ├── cloud_mqtt/                  # MQTT 通信
│   │   ├── include/mqtt_client.h
│   │   └── src/mqtt_client.cpp
│   └── adapters/                    # 协议适配层
│       ├── include/zigbee_adapter.h
│       ├── src/zigbee_adapter.cpp
│       ├── include/uart_adapter.h
│       └── src/uart_adapter.cpp
├── tests/                           # 单元测试与集成测试
│   ├── test_local_device_manager.cpp
│   ├── test_home_device_manager.cpp
│   ├── test_otsl_engine.cpp
│   ├── test_cross_gateway.cpp
│   └── test_integration.cpp
├── scripts/                         # 辅助脚本
│   ├── init_db.sql
│   └── validate_config.py
└── README.md
```

---

## 9. 编译与部署

### 9.1 编译依赖

- C++17 编译器（GCC 8+ / Clang 10+）
- CMake 3.14+
- SQLite3 (>=3.25)
- nlohmann/json (header-only)
- libcurl（可选，用于 HTTP 客户端）
- libmicrohttpd 或 cpp-httplib（用于本地 HTTP API）
- 支持 mDNS 发现（如 avahi-client）

### 9.2 编译步骤

```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release -DSQLITE3_INCLUDE_DIR=/usr/include
make -j4
make install  # 安装到 /usr/local/otsl-gateway
```

### 9.3 配置文件

主配置: `/etc/otsl/gateway.conf`
```ini
[general]
gateway_id = GW_LIVING_001
db_path = /var/lib/otsl/device_state.db
config_path = /etc/otsl/configs

[mqtt]
broker = mqtt.orserver.com
port = 1883
client_id = gateway_GW_LIVING_001
keepalive = 60

[cross_gateway]
http_port = 8080
local_discovery = mdns

[ota]
config_version = 1
```

### 9.4 运行

```bash
/usr/local/otsl-gateway/bin/otsl-gateway --config /etc/otsl/gateway.conf
```

---

## 10. 测试计划

### 10.1 单元测试

- `LocalDeviceManager`: 添加/更新设备、pending 队列压缩、离线待同步
- `HomeDeviceManager`: 增删改查、持久化加载、并发读写
- `DeviceQueryService`: 路由正确性
- `CrossGatewayController`: 本地 HTTP 请求转发、超时处理
- `OTSL` 表达式执行: 各类表达式计算结果

### 10.2 集成测试

| 场景 | 测试步骤 | 预期结果 |
|------|----------|----------|
| 设备孵化 | 模拟 ZigBee 入网 → 网关上报 → 云端返回孵化 → 本地存储 | `devices` 表增加记录，内存中有设备 |
| 本机控制 | APP 发送属性设置 → 网关生成帧 → 模拟设备应答 | 本地状态更新，MQTT 上报 |
| 离网缓存 | 断开 MQTT，设备状态变化 → 检查 pending 表 | 表中新增未同步记录 |
| 恢复同步 | 重连 MQTT → 同步线程运行 | pending 记录逐条上报，标记 synced |
| 跨网关控制 | 网关A 控制网关B的设备 → 本地 HTTP 成功 | 网关B执行，网关A收到结果 |
| 家庭状态同步 | 网关B设备状态变化 → MQTT 广播 → 网关A 更新 home_device_states | 网关A 查询返回新值 |
| 安防模式 | 设置 away 模式，门窗传感器打开 → 上报告警 | 告警被上报（不拦截） |

### 10.3 压力测试

- 200 个本地设备，100 个家庭设备，每秒 500 次状态更新，验证数据库性能和内存稳定性。
- 离网 10 分钟，积累 2000 条 pending 记录，恢复后同步完成时间 < 30 秒。

---

## 11. 风险与应对

| 风险 | 应对措施 |
|------|----------|
| 数据库文件损坏 | 双 Bank 存储 + CRC；定期备份 |
| MQTT 断线重连失败 | 指数退避重试，离线期间 pending 队列保存 |
| 跨网关本地互联超时 | 回退云端转发；配置超时 3s |
| 家庭设备表膨胀 | 自动清理离线超过 30 天的设备（可配置） |
| 表达式执行安全 | 预编译字节码，沙箱执行，禁止系统调用 |
| 多网关状态冲突 | 云端作为唯一权威，网关仅缓存 |

---

## 12. 附录

### 12.1 表达式语法（完整版）

| 类别 | 语法示例 | 说明 |
|------|----------|------|
| 字面量 | `0x01`, `100`, `"hello"` | 十六进制、十进制、字符串 |
| 变量 | `value` | 输入值（JSON 类型） |
| 算术 | `+ - * / %` | 整数运算 |
| 比较 | `== != < > <= >=` | 返回 0/1 |
| 三元 | `cond ? a : b` | 条件表达式 |
| 位运算 | `& \| ^ ~ << >>` | 按位操作 |
| 函数 | `round(x)`, `low(x)`, `high(x)`, `min(a,b)`, `max(a,b)` | 内置函数 |
| 映射 | `{open:0, close:1}[value]` | 对象映射（枚举） |
| 数组访问 | `bytes[0]` | 字节数组索引 |
| 成员访问 | `value.r` | 结构体成员（如 RGB） |

### 12.2 错误码定义

| 错误码 | 含义 |
|--------|------|
| 0 | 成功 |
| -1 | 未知错误 |
| -2 | 设备不存在 |
| -3 | 不支持的能力 (pid) |
| -4 | 没有映射规则 |
| -5 | 协议发送失败 |
| -6 | 跨网关控制失败 |
| -7 | 云端同步失败 |

---

## 13. 版本记录

| 版本 | 日期 | 修改内容 |
|------|------|----------|
| 1.0 | 2026-05-20 | 初始版本（仅 OTSL 引擎） |
| 2.0 | 2026-05-24 | 增加本地/家庭设备管理分离、跨网关控制、业务层、MQTT 接口、全持久化，整合 OTSL 详细设计 |

---

**文档结束**  
如有疑问或需要补充特定模块的详细设计，请联系架构组。