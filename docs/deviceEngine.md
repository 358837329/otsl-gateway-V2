# 欧瑞博物模型（OTSL）完整设计文档 V1.6

## 版本变更说明

- V1.6：所有JSON配置文件增加description字段（顶层说明），用于阐明该文件作用于什么产品/能力，以提升可读性与可维护性。
- V1.5：同Cap多Mapping实现 + Profile.cap_mappings绑定。
- V1.4：pid主键 + CapIdMap独立映射表。
- V1.3及以下：略。

## 目录

- 设计目标与全链路架构
- 核心概念模型
- Mapping多实现机制
- pid cap_id映射表机制
- device_id与端点映射机制
- 嵌入式端内存优化策略
- 无代码协议转换引擎
- JSON文件描述字段规范（V1.6新增）
- 全局原子能力池caps.json
- pid cap_id映射表cap_id_map.json
- 22类设备模板完整配置
- Profile与Mapping绑定
- Mapping池完整配置
- 多语言包
- 通信报文规范
- 落地路线与风险
- 设计闭环对照表

## 1. 设计目标与全链路架构

### 1.1 设计目标

| 目标 | 实现手段 |
|------|----------|
| 设备原子化、组合化 | Capability Pool + Template |

### 1.2 全链路架构

*[原文档此处为图片，描述全链路架构]*

## 2. 核心概念模型

| 层名称 | 主键 | 说明 |
|--------|------|------|
| L0 CapIdMap | pid ↔ cap_id | 双向映射 |

## 3. Mapping 多实现机制

### 3.1 解析优先级

1. Profile.cap_mappings[pid].mapping_id ← 型号显式指定（最高）
2. Template.cap_mappings[pid].mapping_id ← 品类默认（可选）
3. MappingPool 中（pid, protocol, default=true）
4. 不命中 → 错误，上报云端

### 3.2 设备级 Binding 数据结构

```c
typedef struct {
    uint16_t cap_id;
    uint16_t mapping_idx;
} cap_mapping_bind_t;

typedef struct {
    char device_id[16];
    uint16_t zb_short_addr;
    uint64_t ieee_addr;
    uint8_t endpoint;
    uint16_t profile_ref;
    uint8_t protocol;
    uint8_t n_bindings;
    cap_mapping_bind_t bindings[]; // 仅非默认绑定
} ep_map_entry_t;
```

### 3.3 转换流程

```
APP {device_id, pid:"Power", value:true}
↓
EndpointMap.find(device_id) → ep_entry
↓
pid_to_capid("Power") → cap_id=1
↓
resolve_mapping(ep_entry, cap_id)
↓
执行字节码 → ZCL帧/UART帧
```

## 4. pid ↔ cap_id 映射表机制

cap_id_map.json 独立维护，云端版本化下发。

cap_id 分段：
- 0x0001-0x00FF 通用能力
- 0x0100-0x0FFF 行业能力
- 0x1000-0x7FFF 厂商扩展
- 0x8000-0xFFFF 私有/调试

已发布 (pid, cap_id) 永不变更。

## 5. device_id 与端点映射机制

每个 ZigBee endpoint 一个独立 device_id；报文只用 device_id，不携带 ep；EndpointMap 仅网关本地保存（sqlite）。

## 6. 嵌入式端内存优化策略

- Flash: cap_id_map.bin (~1KB) | caps.bin (~10KB) | mappings.bin (~20KB) | templates/profiles
- RAM 常驻 (~7KB): CapIdMap | DefaultMappingTable | ProfileBindings | EndpointMap
- RAM LRU (8KB): Mapping 字节码缓存

## 7. 无代码协议转换引擎

- Mapping 主键 mapping_id，标 pid/protocol/default
- 同 (pid, protocol) 至多一个 default:true，云端构建期校验
- 表达式 cap_id('Pid') 占位符在加载期固化为常量
- 安全：云端预编译字节码、沙箱执行

## 8. JSON 文件描述字段规范 (V1.6 新增)

### 8.1 规范

每个 OTSL JSON 配置文件顶层必须包含 description 字段，简明描述：

| 文件类型 | description 内容要求 |
|----------|----------------------|
| caps.json | 全局原子能力定义总览 |
| cap_id_map.json | pid ↔ cap_id 映射总览 |
| templates/*.json | “适用于哪类设备/品类 + 包含哪些原子能力” |
| profiles/*.json | “适用于哪个厂商哪个型号 + 协议 + 特殊绑定说明” |
| mappings/*.json | “针对哪个原子能力 pid + 哪个协议 + 是否标准/厂商变 + 报文关键差异” |

### 8.2 校验

云端发布期对 description 字段做以下校验：
- 非空、长度 ≥ 8 字符
- 不能为占位符（如 "TODO"、"description"）
- Mapping 文件 description 必须包含 pid 名称

## 9. 全局原子能力池 caps.json

```json
{
  "description": "OTSL全局原子能力池：定义所有跨品类可复用的最小能力单元（Cap）的元数据，包括pid、数据类型、范围、单位、读写权限等；Template/Profile/Mapping均通过pid引用此处定义。",
  "schema_version": "1.6",
  "capabilities": [
    {"pid": "Power", "type": "property", "access": "rw", "data_type": "bool", "desc_i18n": "cap.power"},
    {"pid": "Brightness", "type": "property", "access": "rw", "data_type": "uint8", "range": {"min": 1, "max": 100}, "unit": "%", "desc_i18n": "cap.brightness"},
    {"pid": "ColorTemp", "type": "property", "access": "rw", "data_type": "uint16", "range": {"min": 2700, "max": 6500}, "unit": "K", "desc_i18n": "cap.color_temp"},
    {"pid": "ColorRGB", "type": "property", "access": "rw", "data_type": "struct", "fields": {"r": "uint8", "g": "uint8", "b": "uint8"}, "desc_i18n": "cap.color_rgb"},
    {"pid": "ColorMode", "type": "property", "access": "rw", "data_type": "enum", "values": ["white", "color"], "desc_i18n": "cap.color_mode"},
    {"pid": "LightScene", "type": "property", "access": "rw", "data_type": "enum", "values": ["reading", "relax", "movie", "party", "night"], "desc_i18n": "cap.light_scene"},
    {"pid": "Relay", "type": "property", "access": "rw", "data_type": "bool", "desc_i18n": "cap.relay"},
    {"pid": "KeyPress", "type": "event", "data_type": "enum", "values": ["single", "double", "long", "long_release"], "desc_i18n": "cap.key_press"},
    {"pid": "KeyBinding", "type": "property", "access": "rw", "data_type": "array", "item_schema": "binding_rule", "desc_i18n": "cap.key_binding"},
    {"pid": "LedIndicator", "type": "property", "access": "rw", "data_type": "enum", "values": ["off", "follow", "reverse", "always_on"], "desc_i18n": "cap.led_indicator"},
    {"pid": "FanSpeed", "type": "property", "access": "rw", "data_type": "uint8", "range": {"min": 0, "max": 100}, "unit": "%", "desc_i18n": "cap.fan_speed"},
    {"pid": "FanMode", "type": "property", "access": "rw", "data_type": "enum", "values": ["normal", "natural", "sleep"], "desc_i18n": "cap.fan_mode"},
    {"pid": "FanOscillate", "type": "property", "access": "rw", "data_type": "bool", "desc_i18n": "cap.fan_oscillate"},
    {"pid": "FanTimer", "type": "property", "access": "rw", "data_type": "uint16", "range": {"min": 0, "max": 1440}, "unit": "min", "desc_i18n": "cap.fan_timer"},
    {"pid": "CurtainPosition", "type": "property", "access": "rw", "data_type": "uint8", "range": {"min": 0, "max": 100}, "unit": "%", "desc_i18n": "cap.curtain_position"},
    {"pid": "CurtainAction", "type": "command", "data_type": "enum", "values": ["open", "close", "stop"], "desc_i18n": "cap.curtain_action"},
    {"pid": "CurtainAngle", "type": "property", "access": "rw", "data_type": "int8", "range": {"min": -90, "max": 90}, "unit": "°", "desc_i18n": "cap.curtain_angle"},
    {"pid": "CurtainReverse", "type": "property", "access": "rw", "data_type": "bool", "desc_i18n": "cap.curtain_reverse"},
    {"pid": "AirConMode", "type": "property", "access": "rw", "data_type": "enum", "values": ["cool", "heat", "dry", "fan", "auto"], "desc_i18n": "cap.aircon_mode"},
    {"pid": "TargetTemp", "type": "property", "access": "rw", "data_type": "float", "range": {"min": 16, "max": 32}, "step": 0.5, "unit": "C", "desc_i18n": "cap.target_temp"},
    {"pid": "CurrentTemp", "type": "property", "access": "r", "data_type": "float", "unit": "C", "desc_i18n": "cap.current_temp"},
    {"pid": "AirConFanSpeed", "type": "property", "access": "rw", "data_type": "enum", "values": ["auto", "low", "mid", "high", "turbo"], "desc_i18n": "cap.aircon_fan_speed"},
    {"pid": "SwingMode", "type": "property", "access": "rw", "data_type": "enum", "values": ["off", "vertical", "horizontal", "both"], "desc_i18n": "cap.swing_mode"},
    {"pid": "EcoMode", "type": "property", "access": "rw", "data_type": "bool", "desc_i18n": "cap.eco_mode"},
    {"pid": "HeatingMode", "type": "property", "access": "rw", "data_type": "enum", "values": ["manual", "auto", "eco", "holiday"], "desc_i18n": "cap.heating_mode"},
    {"pid": "HeatingWaterTemp", "type": "property", "access": "rw", "data_type": "float", "range": {"min": 35, "max": 75}, "step": 1, "unit": "C", "desc_i18n": "cap.water_temp"},
    {"pid": "ChildLock", "type": "property", "access": "rw", "data_type": "bool", "desc_i18n": "cap.child_lock"},
    {"pid": "WaterTemp", "type": "property", "access": "rw", "data_type": "float", "range": {"min": 35, "max": 75}, "step": 1, "unit": "C", "desc_i18n": "cap.water_temp"},
    {"pid": "WaterMode", "type": "property", "access": "rw", "data_type": "enum", "values": ["normal", "eco", "fast", "sterilize"], "desc_i18n": "cap.water_mode"},
    {"pid": "WaterRemain", "type": "property", "access": "r", "data_type": "uint8", "unit": "%", "desc_i18n": "cap.water_remain"},
    {"pid": "FreshAirMode", "type": "property", "access": "rw", "data_type": "enum", "values": ["auto", "manual", "sleep", "strong"], "desc_i18n": "cap.fresh_air_mode"},
    {"pid": "FreshAirSpeed", "type": "property", "access": "rw", "data_type": "enum", "values": ["low", "mid", "high"], "desc_i18n": "cap.fresh_air_speed"},
    {"pid": "FilterLife", "type": "property", "access": "r", "data_type": "uint8", "unit": "%", "desc_i18n": "cap.filter_life"},
    {"pid": "PM25", "type": "property", "access": "r", "data_type": "uint16", "unit": "ug/m3", "desc_i18n": "cap.pm25"},
    {"pid": "CO2", "type": "property", "access": "r", "data_type": "uint16", "unit": "ppm", "desc_i18n": "cap.co2"},
    {"pid": "HeatExchange", "type": "property", "access": "rw", "data_type": "bool", "desc_i18n": "cap.heat_exchange"},
    {"pid": "Motion", "type": "event", "data_type": "bool", "desc_i18n": "cap.motion"},
    {"pid": "Presence", "type": "property", "access": "r", "data_type": "bool", "desc_i18n": "cap.presence"},
    {"pid": "Illuminance", "type": "property", "access": "r", "data_type": "uint16", "unit": "lux", "desc_i18n": "cap.illuminance"},
    {"pid": "PresenceDistance", "type": "property", "access": "r", "data_type": "uint16", "unit": "cm", "desc_i18n": "cap.presence_distance"},
    {"pid": "PresenceSensitivity", "type": "property", "access": "rw", "data_type": "uint8", "range": {"min": 1, "max": 10}, "desc_i18n": "cap.presence_sensitivity"},
    {"pid": "ContactState", "type": "property", "access": "r", "data_type": "enum", "values": ["open", "closed"], "desc_i18n": "cap.contact_state"},
    {"pid": "TamperAlarm", "type": "event", "data_type": "bool", "desc_i18n": "cap.tamper_alarm"},
    {"pid": "Humidity", "type": "property", "access": "r", "data_type": "float", "unit": "%RH", "desc_i18n": "cap.humidity"},
    {"pid": "Temperature", "type": "property", "access": "r", "data_type": "float", "unit": "℃", "desc_i18n": "cap.temperature"},
    {"pid": "SosAlarm", "type": "event", "data_type": "bool", "desc_i18n": "cap.sos_alarm"},
    {"pid": "SmokeAlarm", "type": "event", "data_type": "bool", "desc_i18n": "cap.smoke_alarm"},
    {"pid": "SmokeDensity", "type": "property", "access": "r", "data_type": "uint16", "unit": "ppm", "desc_i18n": "cap.smoke_density"},
    {"pid": "SelfTest", "type": "command", "data_type": "bool", "desc_i18n": "cap.self_test"},
    {"pid": "BatteryLevel", "type": "property", "access": "r", "data_type": "uint8", "unit": "%", "desc_i18n": "cap.battery_level"},
    {"pid": "LowBattery", "type": "event", "data_type": "bool", "desc_i18n": "cap.low_battery"},
    {"pid": "FaultAlarm", "type": "event", "data_type": "bitmap", "desc_i18n": "cap.fault_alarm"},
    {"pid": "Online", "type": "property", "access": "r", "data_type": "bool", "desc_i18n": "cap.online"}
  ]
}
```

## 10. pid ↔ cap_id 映射表 cap_id_map.json

```json
{
  "description": "pid ↔ cap_id 双向映射表：字符串 pid 与 uint16 cap_id 一一对应。MCU 端 UART 帧使用 cap_id 索引，网关 RAM 内部索引使用 cap_id，云端/APP 通信只用 pid。已发布条目永不变更。",
  "schema_version": "1.0",
  "map": [
    {"pid": "Power", "cap_id": 1},
    {"pid": "Brightness", "cap_id": 2},
    {"pid": "ColorTemp", "cap_id": 3},
    {"pid": "ColorRGB", "cap_id": 4},
    {"pid": "ColorMode", "cap_id": 5},
    {"pid": "LightScene", "cap_id": 6},
    {"pid": "Relay", "cap_id": 16},
    {"pid": "KeyPress", "cap_id": 17},
    {"pid": "KeyBinding", "cap_id": 18},
    {"pid": "LedIndicator", "cap_id": 19},
    {"pid": "FanSpeed", "cap_id": 32},
    {"pid": "FanMode", "cap_id": 33},
    {"pid": "FanOscillate", "cap_id": 34},
    {"pid": "FanTimer", "cap_id": 35},
    {"pid": "CurtainPosition", "cap_id": 48},
    {"pid": "CurtainAction", "cap_id": 49},
    {"pid": "CurtainAngle", "cap_id": 50},
    {"pid": "CurtainReverse", "cap_id": 51},
    {"pid": "BatteryLevel", "cap_id": 240},
    {"pid": "LowBattery", "cap_id": 241},
    {"pid": "FaultAlarm", "cap_id": 242},
    {"pid": "Online", "cap_id": 243},
    {"pid": "AirConMode", "cap_id": 256},
    {"pid": "TargetTemp", "cap_id": 257},
    {"pid": "CurrentTemp", "cap_id": 258},
    {"pid": "AirConFanSpeed", "cap_id": 259},
    {"pid": "SwingMode", "cap_id": 260},
    {"pid": "EcoMode", "cap_id": 261},
    {"pid": "HeatingMode", "cap_id": 272},
    {"pid": "HeatingWaterTemp", "cap_id": 273},
    {"pid": "ChildLock", "cap_id": 274},
    {"pid": "WaterTemp", "cap_id": 288},
    {"pid": "WaterMode", "cap_id": 289},
    {"pid": "WaterRemain", "cap_id": 290},
    {"pid": "FreshAirMode", "cap_id": 304}
  ]
}
```

## 11. 22类设备模板完整配置

### 11.1 普通灯 templates/light_basic.json

```json
{
  "description": "普通灯（仅开关功能）品类模板：适用于单一 Power 控制的吸顶灯/吊灯/筒灯等基础照明产品。",
  "template_id": "ORV.LIGHT.BASIC",
  "category": "Light",
  "name_i18n": "device.light.basic",
  "icon": "light_basic",
  "endpoints": [{"ep": 1, "type": "Light", "sub_category": "Light", "caps": ["Power"]}]
}
```

### 11.2 调光灯 templates/light_dimmable.json

```json
{
  "description": "调光灯品类模板：适用于支持亮度调节的灯具，包含 Power 与 Brightness 两个原子能力。",
  "template_id": "ORV.LIGHT.DIM",
  "category": "Light",
  "name_i18n": "device.light.dim",
  "icon": "light_dim",
  "endpoints": [{"ep": 1, "type": "Light", "sub_category": "Light", "caps": ["Power", "Brightness"]}]
}
```

### 11.3 色温灯 templates/light_cct.json

```json
{
  "description": "色温灯品类模板：适用于支持冷暖白调节的灯具（CCT），包含 Power/Brightness/ColorTemp。",
  "template_id": "ORV.LIGHT.CCT",
  "category": "Light",
  "name_i18n": "device.light.cct",
  "icon": "light_cct",
  "endpoints": [{"ep": 1, "type": "Light", "sub_category": "Light", "caps": ["Power", "Brightness", "ColorTemp"]}]
}
```

### 11.4 RGBW 灯 templates/light_rgbw.json

```json
{
  "description": "全彩灯（RGBW）品类模板：支持彩色 + 冷暖白 + 场景模式，适用于氛围灯/彩光灯带等。",
  "template_id": "ORV.LIGHT.RGBW",
  "category": "Light",
  "name_i18n": "device.light.rgbw",
  "icon": "light_rgbw",
  "endpoints": [{"ep": 1, "type": "Light", "sub_category": "Light", "caps": ["Power", "Brightness", "ColorTemp", "ColorRGB", "ColorMode", "LightScene"]}]
}
```

### 11.5 一键开关 templates/switch_1k.json

```json
{
  "description": "一键智能开关品类模板：1 路继电器 + 1 个按键，默认按键单击切换本地继电器。",
  "template_id": "ORV.SW.1K",
  "category": "Switch",
  "name_i18n": "device.switch.1key",
  "icon": "switch_1",
  "endpoints": [
    {"ep": 1, "type": "Relay", "sub_category": "Relay", "name_i18n": "device.relay.n1", "caps": ["Relay", "LedIndicator"]},
    {"ep": 2, "type": "Key", "sub_category": "Key", "name_i18n": "device.key.n1", "caps": ["KeyPress", "KeyBinding"]}
  ],
  "default_binding": [
    {"trigger": "ep2.KeyPress.single", "action": {"type": "local", "target_ep": 1, "command": {"pid": "Relay", "value": "toggle"}}}
  ]
}
```

### 11.6 两键开关 templates/switch_2k.json

```json
{
  "description": "2 个按键，按键 N 默认绑定回路 N 切换。",
  "template_id": "ORV.SW.2K",
  "category": "Switch",
  "name_i18n": "device.switch.2key",
  "icon": "switch_2",
  "endpoints": [
    {"ep": 1, "type": "Relay", "sub_category": "Relay", "name_i18n": "device.relay.n1", "caps": ["Relay", "LedIndicator"]},
    {"ep": 2, "type": "Relay", "sub_category": "Relay", "name_i18n": "device.relay.n2", "caps": ["Relay", "LedIndicator"]},
    {"ep": 3, "type": "Key", "sub_category": "Key", "name_i18n": "device.key.n1", "caps": ["KeyPress", "KeyBinding"]},
    {"ep": 4, "type": "Key", "sub_category": "Key", "name_i18n": "device.key.n2", "caps": ["KeyPress", "KeyBinding"]}
  ],
  "default_binding": [
    {"trigger": "ep3.KeyPress.single", "action": {"type": "local", "target_ep": 1, "command": {"pid": "Relay", "value": "toggle"}}},
    {"trigger": "ep4.KeyPress.single", "action": {"type": "local", "target_ep": 2, "command": {"pid": "Relay", "value": "toggle"}}}
  ]
}
```

### 11.7 三键开关 templates/switch_3k.json

```json
{
  "description": "三键智能开关品类模板：3路继电器+3个按键，按键N默认绑定回路N切换。",
  "template_id": "ORV.SW.3K",
  "category": "Switch",
  "name_i18n": "device.switch.3key",
  "icon": "switch_3",
  "endpoints": [
    {"ep": 1, "type": "Relay", "sub_category": "Relay", "name_i18n": "device.relay.n1", "caps": ["Relay", "LedIndicator"]},
    {"ep": 2, "type": "Relay", "sub_category": "Relay", "name_i18n": "device.relay.n2", "caps": ["Relay", "LedIndicator"]},
    {"ep": 3, "type": "Relay", "sub_category": "Relay", "name_i18n": "device.relay.n3", "caps": ["Relay", "LedIndicator"]},
    {"ep": 4, "type": "Key", "sub_category": "Key", "name_i18n": "device.key.n1", "caps": ["KeyPress", "KeyBinding"]},
    {"ep": 5, "type": "Key", "sub_category": "Key", "name_i18n": "device.key.n2", "caps": ["KeyPress", "KeyBinding"]},
    {"ep": 6, "type": "Key", "sub_category": "Key", "name_i18n": "device.key.n3", "caps": ["KeyPress", "KeyBinding"]}
  ],
  "default_binding": [
    {"trigger": "ep4.KeyPress.single", "action": {"type": "local", "target_ep": 1, "command": {"pid": "Relay", "value": "toggle"}}},
    {"trigger": "ep5.KeyPress.single", "action": {"type": "local", "target_ep": 2, "command": {"pid": "Relay", "value": "toggle"}}},
    {"trigger": "ep6.KeyPress.single", "action": {"type": "local", "target_ep": 3, "command": {"pid": "Relay", "value": "toggle"}}}
  ]
}
```

### 11.8 四键开关 templates/switch_4k.json

```json
{
  "description": "四键智能开关品类模板：4 路继电器 + 4 个按键，按键 N 默认绑定回路 N 切换。",
  "template_id": "ORV.SW.4K",
  "category": "Switch",
  "name_i18n": "device.switch.4key",
  "icon": "switch_4",
  "endpoints": [
    {"ep": 1, "type": "Relay", "sub_category": "Relay", "name_i18n": "device.relay.n1", "caps": ["Relay", "LedIndicator"]},
    {"ep": 2, "type": "Relay", "sub_category": "Relay", "name_i18n": "device.relay.n2", "caps": ["Relay", "LedIndicator"]},
    {"ep": 3, "type": "Relay", "sub_category": "Relay", "name_i18n": "device.relay.n3", "caps": ["Relay", "LedIndicator"]},
    {"ep": 4, "type": "Relay", "sub_category": "Relay", "name_i18n": "device.relay.n4", "caps": ["Relay", "LedIndicator"]},
    {"ep": 5, "type": "Key", "sub_category": "Key", "name_i18n": "device.key.n1", "caps": ["KeyPress", "KeyBinding"]},
    {"ep": 6, "type": "Key", "sub_category": "Key", "name_i18n": "device.key.n2", "caps": ["KeyPress", "KeyBinding"]},
    {"ep": 7, "type": "Key", "sub_category": "Key", "name_i18n": "device.key.n3", "caps": ["KeyPress", "KeyBinding"]},
    {"ep": 8, "type": "Key", "sub_category": "Key", "name_i18n": "device.key.n4", "caps": ["KeyPress", "KeyBinding"]}
  ],
  "default_binding": [
    {"trigger": "ep5.KeyPress.single", "action": {"type": "local", "target_ep": 1, "command": {"pid": "Relay", "value": "toggle"}}},
    {"trigger": "ep6.KeyPress.single", "action": {"type": "local", "target_ep": 2, "command": {"pid": "Relay", "value": "toggle"}}},
    {"trigger": "ep7.KeyPress.single", "action": {"type": "local", "target_ep": 3, "command": {"pid": "Relay", "value": "toggle"}}},
    {"trigger": "ep8.KeyPress.single", "action": {"type": "local", "target_ep": 4, "command": {"pid": "Relay", "value": "toggle"}}}
  ]
}
```

### 11.9 风扇 templates/fan.json

```json
{
  "description": "风扇品类模板：支持开关、风速、模式、摆头、定时关机，适用于落地扇/壁扇/吊扇。",
  "template_id": "ORV.FAN",
  "category": "Fan",
  "name_i18n": "device.fan",
  "icon": "fan",
  "endpoints": [{"ep": 1, "type": "Fan", "sub_category": "Fan", "caps": ["Power", "FanSpeed", "FanMode", "FanOscillate", "FanTimer"]}]
}
```

### 11.10 对开窗帘 templates/curtain_double.json

```json
{
  "description": "对开窗帘品类模板：左右双开式窗帘电机，支持位置百分比、开/关/停、电机反转设置。",
  "template_id": "ORV.CURTAIN.DOUBLE",
  "category": "Curtain",
  "name_i18n": "device.curtain.double",
  "icon": "curtain_double",
  "endpoints": [{"ep": 1, "type": "Curtain", "sub_category": "Curtain", "caps": ["CurtainPosition", "CurtainAction", "CurtainReverse"]}]
}
```

### 11.11 卷帘 templates/curtain_roller.json

```json
{
  "description": "卷帘品类模板：上下卷动型窗帘电机，支持位置百分比、开/关/停。",
  "template_id": "ORV.CURTAIN.ROLLER",
  "category": "Curtain",
  "name_i18n": "device.curtain.roller",
  "icon": "curtain_roller",
  "endpoints": [{"ep": 1, "type": "Curtain", "sub_category": "Curtain", "caps": ["CurtainPosition", "CurtainAction"]}]
}
```

### 11.12 百叶窗 templates/curtain_venetian.json

```json
{
  "description": "百叶窗品类模板：在卷帘基础上额外支持叶片角度（-90°~90°）调节。",
  "template_id": "ORV.CURTAIN.VENETIAN",
  "category": "Curtain",
  "name_i18n": "device.curtain.venetian",
  "icon": "curtain_venetian",
  "endpoints": [{"ep": 1, "type": "Curtain", "sub_category": "Curtain", "caps": ["CurtainPosition", "CurtainAction", "CurtainAngle", "CurtainReverse"]}]
}
```

### 11.13 空调 templates/air_conditioner.json

```json
{
  "description": "空调品类模板：覆盖制冷/制热/除湿/送风/自动模式、目标温度、风速、摆风、节能、童锁等完整调能力。",
  "template_id": "ORV.AIRCON",
  "category": "AirConditioner",
  "name_i18n": "device.aircon",
  "icon": "aircon",
  "endpoints": [{"ep": 1, "type": "AirCon", "sub_category": "AirCon", "caps": ["Power", "AirConMode", "TargetTemp", "CurrentTemp", "AirConFanSpeed", "SwingMode", "EcoMode", "ChildLock"]}]
}
```

### 11.14 地暖 templates/floor_heating.json

```json
{
  "description": "地暖控制器品类模板：包含目标温度、当前温度、模式、水温、童锁等。",
  "template_id": "ORV.HEATING",
  "category": "FloorHeating",
  "name_i18n": "device.heating",
  "icon": "heating",
  "endpoints": [{"ep": 1, "type": "Heating", "sub_category": "Heating", "caps": ["Power", "TargetTemp", "CurrentTemp", "HeatingMode", "HeatingWaterTemp", "ChildLock"]}]
}
```

### 11.15 热水器 templates/water_heater.json

```json
{
  "description": "热水器品类模板：支持水温设定、模式（普通/节能/快速/杀菌）、剩余水量提示、童锁。",
  "template_id": "ORV.WATERHEATER",
  "category": "WaterHeater",
  "name_i18n": "device.waterheater",
  "icon": "waterheater",
  "endpoints": [{"ep": 1, "type": "WaterHeater", "sub_category": "WaterHeater", "caps": ["Power", "WaterTemp", "WaterMode", "WaterRemain", "ChildLock"]}]
}
```

### 11.16 新风 templates/fresh_air.json

```json
{
  "description": "新风系统品类模板：含模式、风速、滤芯寿命、PM2.5/CO2/温度监测、热交换控制。",
  "template_id": "ORV.FRESHAIR",
  "category": "FreshAir",
  "name_i18n": "device.freshair",
  "icon": "freshair",
  "endpoints": [{"ep": 1, "type": "FreshAir", "sub_category": "FreshAir", "caps": ["Power", "FreshAirMode", "FreshAirSpeed", "FilterLife", "PM25", "CO2", "HeatExchange", "Temperature"]}]
}
```

### 11.17 人体红外传感器 templates/sensor_pir.json

```json
{
  "description": "人体红外（PIR）运动传感器品类模板：电池供电，含Motion事件、照度、电量、低电量告警。",
  "template_id": "ORV.SENSOR.PIR",
  "category": "Sensor",
  "name_i18n": "device.sensor.pir",
  "icon": "sensor_pir",
  "power": "battery",
  "endpoints": [{"ep": 1, "type": "Sensor", "sub_category": "Sensor", "caps": ["Motion", "Illuminance", "BatteryLevel", "LowBattery"]}]
}
```

### 11.18 人体存在传感器 templates/sensor_presence.json

```json
{
  "description": "毫米波人体存在传感器品类模板：有线供电，提供持续存在/距离/灵敏度/照度。",
  "template_id": "ORV.SENSOR.PRESENCE",
  "category": "Sensor",
  "name_i18n": "device.sensor.presence",
  "icon": "sensor_presence",
  "power": "wired",
  "endpoints": [{"ep": 1, "type": "Sensor", "sub_category": "Sensor", "caps": ["Presence", "PresenceDistance", "PresenceSensitivity", "Illuminance"]}]
}
```

### 11.19 门窗传感器 templates/sensor_contact.json

```json
{
  "description": "门窗磁传感器品类模板：电池供电，含开/关状态、防拆告警、电量信息。",
  "template_id": "ORV.SENSOR.CONTACT",
  "category": "Sensor",
  "name_i18n": "device.sensor.contact",
  "icon": "sensor_contact",
  "power": "battery",
  "endpoints": [{"ep": 1, "type": "Sensor", "sub_category": "Sensor", "caps": ["ContactState", "TamperAlarm", "BatteryLevel", "LowBattery"]}]
}
```

### 11.20 温湿度传感器 templates/sensor_thp.json

```json
{
  "description": "温湿度传感器品类模板：电池供电，定期上报温度与湿度。",
  "template_id": "ORV.SENSOR.THP",
  "category": "Sensor",
  "name_i18n": "device.sensor.thp",
  "icon": "sensor_thp",
  "power": "battery",
  "endpoints": [{"ep": 1, "type": "Sensor", "sub_category": "Sensor", "caps": ["Temperature", "Humidity", "BatteryLevel", "LowBattery"]}]
}
```

### 11.21 紧急按钮 templates/sos_button.json

```json
{
  "description": "一键 SOS 紧急按钮品类模板：电池供电，触发紧急告警事件。",
  "template_id": "ORV.SOS",
  "category": "Alarm",
  "name_i18n": "device.sos",
  "icon": "sos",
  "power": "battery",
  "endpoints": [{"ep": 1, "type": "Alarm", "sub_category": "Alarm", "caps": ["SosAlarm", "BatteryLevel", "LowBattery"]}]
}
```

### 11.22 烟雾报警器 templates/smoke_detector.json

```json
{
  "description": "烟雾报警器品类模板：电池供电，含告警事件、烟雾浓度、自检命令、故障告警。",
  "template_id": "ORV.SMOKE",
  "category": "Alarm",
  "name_i18n": "device.smoke",
  "icon": "smoke",
  "power": "battery",
  "endpoints": [{"ep": 1, "type": "Alarm", "sub_category": "Alarm", "caps": ["SmokeAlarm", "SmokeDensity", "SelfTest", "BatteryLevel", "LowBattery", "FaultAlarm"]}]
}
```

## 12. Profile 与 Mapping 绑定

### 12.1 欧瑞博色温灯 S30Pro

```json
{
  "description": "欧瑞博色温灯 S30Pro：基于 ORV.LIGHT.CCT 模板，ZigBee 标准协议，色温范围 2700K~6500K，无需 mapping 覆盖。",
  "profile_id": "ORV.LIGHT.CCT.S30Pro",
  "based_on": "ORV.LIGHT.CCT",
  "model": "S30Pro",
  "manufacturer": "ORVIBO",
  "protocol": "zigbee"
}
```

### 12.2 厂商 A 普通灯 A01 (Power 极性相反)

```json
{
  "description": "厂商A型号A01普通灯：ZigBee协议，但开/关字节与标准ZCL相反（开=0x00），Power能力绑定到MAP.Power.ZB.Inverse。",
  "profile_id": "ORV.LIGHT.BASIC.VendorA01",
  "based_on": "ORV.LIGHT.BASIC",
  "model": "A01",
  "manufacturer": "VendorA",
  "protocol": "zigbee",
  "cap_mappings": {
    "Power": {"mapping_id": "MAP.Power.ZB.Inverse"}
  }
}
```

### 12.3 厂商 B 调光灯 B10 (私有 cluster)

```json
{
  "description": "厂商B型号B10调光灯：Power与Brightness均使用厂商私有cluster 0xFD01/0xFD02实现，亮度原始范围0~1000。",
  "profile_id": "ORV.LIGHT.DIM.VendorB10",
  "based_on": "ORV.LIGHT.DIM",
  "model": "B10",
  "manufacturer": "VendorB",
  "protocol": "zigbee",
  "cap_mappings": {
    "Power": {"mapping_id": "MAP.Power.ZB.VendorB"},
    "Brightness": {"mapping_id": "MAP.Brightness.ZB.VendorB"}
  },
  "overrides": {"ep1.Brightness.range": {"min": 5, "max": 100}}
}
```

### 12.4 厂商 C 空调 AC200 (SwingMode 私有)

```json
{
  "description": "厂商C型号AC200空调：主体走标准HVAC cluster，仅摆风功能SwingMode使用厂商私有簇0xFD02实现。",
  "profile_id": "ORV.AIRCON.VendorC.AC200",
  "based_on": "ORV.AIRCON",
  "model": "AC200",
  "manufacturer": "VendorC",
  "protocol": "zigbee",
  "cap_mappings": {
    "SwingMode": {"mapping_id": "MAP.SwingMode.ZB.VendorC"}
  }
}
```

### 12.5 厂商 D 三键开关 SW3 (KeyPress 私有事件)

```json
{
  "description": "厂商D型号SW3三键开关：Relay走标准OnOff cluster，KeyPress事件由厂商私有簇0xFD30上报。",
  "profile_id": "ORV.SW.3K.VendorD.SW3",
  "based_on": "ORV.SW.3K",
  "model": "SW3",
  "manufacturer": "VendorD",
  "protocol": "zigbee",
  "cap_mappings": {
    "KeyPress": {"mapping_id": "MAP.KeyPress.ZB.VendorD"}
  }
}
```

### 12.6 厂商 E UART 色温灯

```json
{
  "description": "厂商E型号E-CCT-01色温灯：UART协议接入，Power使用厂商私有帧头0x55，其余Brightness/ColorTemp走标准UART协议。",
  "profile_id": "ORV.LIGHT.CCT.UartVendorE",
  "based_on": "ORV.LIGHT.CCT",
  "model": "E-CCT-01",
  "manufacturer": "VendorE",
  "protocol": "uart",
  "cap_mappings": {
    "Power": {"mapping_id": "MAP.Power.UART.VendorE"},
    "Brightness": {"mapping_id": "MAP.Brightness.UART.Std"},
    "ColorTemp": {"mapping_id": "MAP.ColorTemp.UART.Std"}
  }
}
```

### 12.7 欧瑞博色温灯 + PIR 复合设备

```json
{
  "description": "欧瑞博L-CCT-PIR-V1带人体感应的色温灯：在ORV.LIGHT.CCT基础上额外增加PIR端点，提供Motion与Illuminance。",
  "profile_id": "ORV.LIGHT.CCT.PIR.V1",
  "based_on": "ORV.LIGHT.CCT",
  "model": "L-CCT-PIR-V1",
  "manufacturer": "ORVIBO",
  "protocol": "zigbee",
  "extra_endpoints": [
    {"ep": 2, "type": "Sensor", "sub_category": "Sensor", "caps": ["Motion", "Illuminance"]}
  ],
  "overrides": {"ep1.ColorTemp.range": {"min": 3000, "max": 6000}}
}
```

### 12.8 欧瑞博 UART 三键开关 U10

```json
{
  "description": "欧瑞博U10三键开关：UART协议接入MCU，所有Cap走标准UART Mapping。",
  "profile_id": "ORV.SW.3K.U10",
  "based_on": "ORV.SW.3K",
  "model": "U10",
  "manufacturer": "ORVIBO",
  "protocol": "uart"
}
```

## 13. Mapping 池完整配置

命名约定：标准 MAP.<Pid>.<ZB|UART>.Std（default:true）；厂商变体 MAP.<Pid>.<ZB|UART>.<VendorTag>。

### 13.1 ZigBee 标准 Mapping

#### mappings/zigbee/power_std.json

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

#### mappings/zigbee/brightness_std.json

```json
{
  "description": "标准 ZigBee Level Control cluster (0x0008) 实现 Brightness 能力：百分比 0~100 映射到 ZCL 0~254。",
  "mapping_id": "MAP.Brightness.ZB.Std",
  "pid": "Brightness",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0x0008", "cmd": "0x04", "payload_expr": "[round(value*254/100),0x00,0x0A]"},
  "uplink": {"cluster": "0x0008", "attr": "0x0000", "transform_expr": "round(raw*100/254)"}
}
```

#### mappings/zigbee/color_temp_std.json

```json
{
  "description": "标准 ZigBee Color Control cluster (0x0300) 实现 ColorTemp 能力：Kelvin 和 Mireds 转换。",
  "mapping_id": "MAP.ColorTemp.ZB.Std",
  "pid": "ColorTemp",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0x0300", "cmd": "0x0A", "payload_expr": "[low(mireds(value)),high(mireds(value)),0x00,0x0A]"},
  "uplink": {"cluster": "0x0300", "attr": "0x0007", "transform_expr": "1000000/raw"}
}
```

#### mappings/zigbee/color_rgb_std.json

```json
{
  "description": "标准 ZigBee Color Control cluster (0x0300) Move-to-Hue-and-Saturation 命令实现 ColorRGB 能力：RGB 和 HSV 转换。",
  "mapping_id": "MAP.ColorRGB.ZB.Std",
  "pid": "ColorRGB",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0x0300", "cmd": "0x06", "payload_expr": "[hue(value),sat(value),0x00,0x0A]"},
  "uplink": {"cluster": "0x0300", "attrs": ["0x0000", "0x0001"], "transform": "hsv_to_rgb"}
}
```

#### mappings/zigbee/color_mode_std.json

```json
{
  "description": "标准 ZigBee Color Control cluster 属性 ColorMode (0x0008) 实现 ColorMode：white=2, color=0。",
  "mapping_id": "MAP.ColorMode.ZB.Std",
  "pid": "ColorMode",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0x0300", "attr": "0x0008", "write": true, "value_map": {"white": 2, "color": 0}},
  "uplink": {"cluster": "0x0300", "attr": "0x0008", "transform": "reverse_value_map"}
}
```

#### mappings/zigbee/relay_std.json

```json
{
  "description": "标准 ZigBee OnOff cluster (0x0006) 实现 Relay 能力 (开关回路)：等同 Power 实现。",
  "mapping_id": "MAP.Relay.ZB.Std",
  "pid": "Relay",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0x0006", "set": {"cmd_expr": "value?0x01:0x00", "payload": []}},
  "uplink": {"cluster": "0x0006", "attr": "0x0000", "data_type": "bool", "transform": "raw"}
}
```

#### mappings/zigbee/key_press_std.json

```json
{
  "description": "标准 ZigBee OnOff cluster 命令上报实现 KeyPress 事件：0x00=单击，0x01=双击，0x02=长按。",
  "mapping_id": "MAP.KeyPress.ZB.Std",
  "pid": "KeyPress",
  "protocol": "zigbee",
  "default": true,
  "uplink": {"cluster": "0x0006", "cmd_in": ["0x00", "0x01", "0x02"], "transform_map": {"0x00": "single", "0x01": "double", "0x02": "long"}}
}
```

#### mappings/zigbee/led_indicator_std.json

```json
{
  "description": "欧瑞博私有 cluster 0xFC00 attr 0x0001 实现 LedIndicator：off/follow/reverse/always_on 四档。",
  "mapping_id": "MAP.LedIndicator.ZB.Std",
  "pid": "LedIndicator",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0xFC00", "attr": "0x0001", "write": true, "value_map": {"off": 0, "follow": 1, "reverse": 2, "always_on": 3}},
  "uplink": {"cluster": "0xFC00", "attr": "0x0001", "transform": "reverse_value_map"}
}
```

#### mappings/zigbee/fan_speed_std.json

```json
{
  "description": "标准 ZigBee FanControl cluster (0x0202) 实现风扇 FanSpeed：百分比 0~100 映射到 0~5。",
  "mapping_id": "MAP.FanSpeed.ZB.Std",
  "pid": "FanSpeed",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0x0202", "attr": "0x0000", "write": true, "value_expr": "round(value/20)"},
  "uplink": {"cluster": "0x0202", "attr": "0x0000", "transform_expr": "raw*20"}
}
```

#### mappings/zigbee/fan_mode_std.json

```json
{
  "description": "欧瑞博私有 cluster 0xFC10 实现 FanMode（普通/自然风/睡眠风）。",
  "mapping_id": "MAP.FanMode.ZB.Std",
  "pid": "FanMode",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0xFC10", "attr": "0x0001", "write": true, "value_map": {"normal": 0, "natural": 1, "sleep": 2}},
  "uplink": {"cluster": "0xFC10", "attr": "0x0001", "transform": "reverse_value_map"}
}
```

#### mappings/zigbee/curtain_position_std.json

```json
{
  "description": "标准 ZigBee WindowCovering cluster (0x0102) 实现 CurtainPosition：注意 ZCL 0=开,100=关，与业务定义相反，做 100-x 反转。",
  "mapping_id": "MAP.CurtainPosition.ZB.Std",
  "pid": "CurtainPosition",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0x0102", "cmd": "0x05", "payload_expr": "[100-value]"},
  "uplink": {"cluster": "0x0102", "attr": "0x0008", "transform_expr": "100-raw"}
}
```

#### mappings/zigbee/curtain_action_std.json

```json
{
  "description": "标准 ZigBee WindowCovering cluster 命令实现 CurtainAction：open=0x00, close=0x01, stop=0x02。",
  "mapping_id": "MAP.CurtainAction.ZB.Std",
  "pid": "CurtainAction",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0x0102", "cmd_map": {"open": "0x00", "close": "0x01", "stop": "0x02"}}
}
```

#### mappings/zigbee/curtain_angle_std.json

```json
{
  "description": "百叶窗叶片角度 CurtainAngle：使用 WindowCovering cluster attr 0x0013，业务 -90°~90° 偏移 +90 转 0~180 存储。",
  "mapping_id": "MAP.CurtainAngle.ZB.Std",
  "pid": "CurtainAngle",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0x0102", "attr": "0x0013", "write": true, "value_expr": "value+90"},
  "uplink": {"cluster": "0x0102", "attr": "0x0013", "transform_expr": "raw-90"}
}
```

#### mappings/zigbee/aircon_mode_std.json

```json
{
  "description": "标准 ZigBee Thermostat cluster (0x0201) attr SystemMode (0x001C) 实现空调 AirConMode：auto=1, cool=3, heat=4, dry=8, fan=7。",
  "mapping_id": "MAP.AirConMode.ZB.Std",
  "pid": "AirConMode",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0x0201", "attr": "0x001C", "write": true, "value_map": {"auto": 1, "cool": 3, "heat": 4, "dry": 8, "fan": 7}},
  "uplink": {"cluster": "0x0201", "attr": "0x001C", "transform": "reverse_value_map"}
}
```

#### mappings/zigbee/target_temp_std.json

```json
{
  "description": "标准 ZigBee Thermostat cluster OccupiedCoolingSetpoint/HeatingSetpoint (0x0011) 实现 TargetTemp：°C×100 整数化。",
  "mapping_id": "MAP.TargetTemp.ZB.Std",
  "pid": "TargetTemp",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0x0201", "attr": "0x0011", "write": true, "value_expr": "value*100"},
  "uplink": {"cluster": "0x0201", "attr": "0x0011", "transform_expr": "raw/100"}
}
```

#### mappings/zigbee/current_temp_std.json

```json
{
  "description": "标准 ZigBee Thermostat cluster LocalTemperature (0x0000) 实现 CurrentTemp：°C×100 反算。",
  "mapping_id": "MAP.CurrentTemp.ZB.Std",
  "pid": "CurrentTemp",
  "protocol": "zigbee",
  "default": true,
  "uplink": {"cluster": "0x0201", "attr": "0x0000", "transform_expr": "raw/100"}
}
```

#### mappings/zigbee/aircon_fan_speed_std.json

```json
{
  "description": "标准 ZigBee FanControl cluster 实现空调风速 AirConFanSpeed：auto=5, low=1, mid=2, high=3, turbo=4。",
  "mapping_id": "MAP.AirConFanSpeed.ZB.Std",
  "pid": "AirConFanSpeed",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0x0202", "attr": "0x0000", "write": true, "value_map": {"auto": 5, "low": 1, "mid": 2, "high": 3, "turbo": 4}},
  "uplink": {"cluster": "0x0202", "attr": "0x0000", "transform": "reverse_value_map"}
}
```

#### mappings/zigbee/swing_mode_std.json

```json
{
  "description": "欧瑞博私有 cluster 0xFC20 attr 0x0001 实现空调摆风 SwingMode：off/vertical/horizontal/both。",
  "mapping_id": "MAP.SwingMode.ZB.Std",
  "pid": "SwingMode",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0xFC20", "attr": "0x0001", "write": true, "value_map": {"off": 0, "vertical": 1, "horizontal": 2, "both": 3}},
  "uplink": {"cluster": "0xFC20", "attr": "0x0001", "transform": "reverse_value_map"}
}
```

#### mappings/zigbee/eco_mode_std.json

```json
{
  "description": "欧瑞博私有 cluster 0xFC20 attr 0x0002 实现空调节能模式 EcoMode。",
  "mapping_id": "MAP.EcoMode.ZB.Std",
  "pid": "EcoMode",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0xFC20", "attr": "0x0002", "write": true, "value_expr": "value?1:0"},
  "uplink": {"cluster": "0xFC20", "attr": "0x0002", "data_type": "bool", "transform": "raw"}
}
```

#### mappings/zigbee/child_lock_std.json

```json
{
  "description": "欧瑞博私有 cluster 0xFC00 attr 0x0010 实现 ChildLock 童锁能力。",
  "mapping_id": "MAP.ChildLock.ZB.Std",
  "pid": "ChildLock",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0xFC00", "attr": "0x0010", "write": true, "value_expr": "value?1:0"},
  "uplink": {"cluster": "0xFC00", "attr": "0x0010", "data_type": "bool", "transform": "raw"}
}
```

#### mappings/zigbee/heating_mode_std.json

```json
{
  "description": "欧瑞博私有 cluster 0xFC30 实现地暖 HeatingMode：manual/auto/eco/holiday。",
  "mapping_id": "MAP.HeatingMode.ZB.Std",
  "pid": "HeatingMode",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0xFC30", "attr": "0x0001", "write": true, "value_map": {"manual": 0, "auto": 1, "eco": 2, "holiday": 3}},
  "uplink": {"cluster": "0xFC30", "attr": "0x0001", "transform": "reverse_value_map"}
}
```

#### mappings/zigbee/water_temp_std.json

```json
{
  "description": "欧瑞博私有 cluster 0xFC40 实现热水器水温 WaterTemp。",
  "mapping_id": "MAP.WaterTemp.ZB.Std",
  "pid": "WaterTemp",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0xFC40", "attr": "0x0001", "write": true, "value_expr": "value"},
  "uplink": {"cluster": "0xFC40", "attr": "0x0001", "transform": "raw"}
}
```

#### mappings/zigbee/fresh_air_mode_std.json

```json
{
  "description": "欧瑞博私有 cluster 0xFC50 实现新风系统 FreshAirMode：auto/manual/sleep/strong。",
  "mapping_id": "MAP.FreshAirMode.ZB.Std",
  "pid": "FreshAirMode",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0xFC50", "attr": "0x0001", "write": true, "value_map": {"auto": 0, "manual": 1, "sleep": 2, "strong": 3}},
  "uplink": {"cluster": "0xFC50", "attr": "0x0001", "transform": "reverse_value_map"}
}
```

#### mappings/zigbee/pm25_std.json

```json
{
  "description": "标准 ZigBee PM2.5 Measurement cluster (0x042A) 实现 PM25 上报。",
  "mapping_id": "MAP.PM25.ZB.Std",
  "pid": "PM25",
  "protocol": "zigbee",
  "default": true,
  "uplink": {"cluster": "0x042A", "attr": "0x0000", "transform": "raw"}
}
```

#### mappings/zigbee/co2_std.json

```json
{
  "description": "标准 ZigBee CO2 Measurement cluster (0x040D) 实现 CO2 上报。",
  "mapping_id": "MAP.CO2.ZB.Std",
  "pid": "CO2",
  "protocol": "zigbee",
  "default": true,
  "uplink": {"cluster": "0x040D", "attr": "0x0000", "transform": "raw"}
}
```

#### mappings/zigbee/motion_std.json

```json
{
  "description": "标准 ZigBee IAS Zone cluster (0x0500) ZoneStatus bit0 实现 PIR Motion 事件。",
  "mapping_id": "MAP.Motion.ZB.Std",
  "pid": "Motion",
  "protocol": "zigbee",
  "default": true,
  "uplink": {"cluster": "0x0500", "cmd": "0x00", "bit": 0, "transform": "bit_bool"}
}
```

#### mappings/zigbee/presence_std.json

```json
{
  "description": "标准 ZigBee Occupancy Sensing cluster (0x0406) 实现毫米波 Presence 状态。",
  "mapping_id": "MAP.Presence.ZB.Std",
  "pid": "Presence",
  "protocol": "zigbee",
  "default": true,
  "uplink": {"cluster": "0x0406", "attr": "0x0000", "data_type": "bool", "transform": "raw"}
}
```

#### mappings/zigbee/illuminance_std.json

```json
{
  "description": "标准 ZigBee Illuminance Measurement cluster (0x0400) 实现 Illuminance：raw 为 10000*log10(lux)+1。",
  "mapping_id": "MAP.Illuminance.ZB.Std",
  "pid": "Illuminance",
  "protocol": "zigbee",
  "default": true,
  "uplink": {"cluster": "0x0400", "attr": "0x0000", "transform_expr": "pow(10,(raw-1)/10000)"}
}
```

#### mappings/zigbee/contact_state_std.json

```json
{
  "description": "标准 ZigBee IAS Zone bit0 实现门窗传感器 ContactState：0=closed, 1=open。",
  "mapping_id": "MAP.ContactState.ZB.Std",
  "pid": "ContactState",
  "protocol": "zigbee",
  "default": true,
  "uplink": {"cluster": "0x0500", "cmd": "0x00", "bit": 0, "transform_map": {"0": "closed", "1": "open"}}
}
```

#### mappings/zigbee/tamper_alarm_std.json

```json
{
  "description": "标准 ZigBee IAS Zone bit2 实现防拆告警 TamperAlarm。",
  "mapping_id": "MAP.TamperAlarm.ZB.Std",
  "pid": "TamperAlarm",
  "protocol": "zigbee",
  "default": true,
  "uplink": {"cluster": "0x0500", "cmd": "0x00", "bit": 2, "transform": "bit_bool"}
}
```

#### mappings/zigbee/humidity_std.json

```json
{
  "description": "标准 ZigBee Relative Humidity cluster (0x0405) 实现 Humidity：raw/100 转 %RH。",
  "mapping_id": "MAP.Humidity.ZB.Std",
  "pid": "Humidity",
  "protocol": "zigbee",
  "default": true,
  "uplink": {"cluster": "0x0405", "attr": "0x0000", "transform_expr": "raw/100"}
}
```

#### mappings/zigbee/temperature_std.json

```json
{
  "description": "标准 ZigBee Temperature Measurement cluster (0x0402) 实现 Temperature：raw/100 转 ℃。",
  "mapping_id": "MAP.Temperature.ZB.Std",
  "pid": "Temperature",
  "protocol": "zigbee",
  "default": true,
  "uplink": {"cluster": "0x0402", "attr": "0x0000", "transform_expr": "raw/100"}
}
```

#### mappings/zigbee/sos_alarm_std.json

```json
{
  "description": "标准 ZigBee IAS Zone bit2 实现 SOS 紧急按钮告警事件。",
  "mapping_id": "MAP.SosAlarm.ZB.Std",
  "pid": "SosAlarm",
  "protocol": "zigbee",
  "default": true,
  "uplink": {"cluster": "0x0500", "cmd": "0x00", "bit": 2, "transform": "bit_bool"}
}
```

#### mappings/zigbee/smoke_alarm_std.json

```json
{
  "description": "标准 ZigBee IAS Zone bit0 实现烟雾报警器告警事件。",
  "mapping_id": "MAP.SmokeAlarm.ZB.Std",
  "pid": "SmokeAlarm",
  "protocol": "zigbee",
  "default": true,
  "uplink": {"cluster": "0x0500", "cmd": "0x00", "bit": 0, "transform": "bit_bool"}
}
```

#### mappings/zigbee/self_test_std.json

```json
{
  "description": "标准 ZigBee IAS Zone InitiateNormalOperationMode 命令实现烟感自检 SelfTest。",
  "mapping_id": "MAP.SelfTest.ZB.Std",
  "pid": "SelfTest",
  "protocol": "zigbee",
  "default": true,
  "downlink": {"cluster": "0x0500", "cmd": "0x02", "payload": [0x01]}
}
```

#### mappings/zigbee/battery_level_std.json

```json
{
  "description": "标准 ZigBee Power Configuration cluster BatteryPercentageRemaining (0x0021) 实现 BatteryLevel：raw/2 = %。",
  "mapping_id": "MAP.BatteryLevel.ZB.Std",
  "pid": "BatteryLevel",
  "protocol": "zigbee",
  "default": true,
  "uplink": {"cluster": "0x0001", "attr": "0x0021", "transform_expr": "raw/2"}
}
```

#### mappings/zigbee/low_battery_std.json

```json
{
  "description": "标准 ZigBee IAS Zone bit3 实现 LowBattery 低电量告警事件。",
  "mapping_id": "MAP.LowBattery.ZB.Std",
  "pid": "LowBattery",
  "protocol": "zigbee",
  "default": true,
  "uplink": {"cluster": "0x0500", "cmd": "0x00", "bit": 3, "transform": "bit_bool"}
}
```

### 13.2 ZigBee 厂商变体 Mapping

#### mappings/zigbee/power_inverse.json

```json
{
  "description": "非标 Power 实现 (极性相反)：适用于某些厂商灯具开=0x00、关=0x01 的反逻辑产品。",
  "mapping_id": "MAP.Power.ZB.Inverse",
  "pid": "Power",
  "protocol": "zigbee",
  "default": false,
  "downlink": {"cluster": "0x0006", "set": {"cmd_expr": "value?0x00:0x01", "payload": []}},
  "uplink": {"cluster": "0x0006", "attr": "0x0000", "data_type": "bool", "transform_expr": "!raw"}
}
```

#### mappings/zigbee/power_vendor_b.json

```json
{
  "description": "厂商 B 私有 Power 实现：使用 cluster 0xFD01 cmd 0x10, payload 0xA5=开/0x5A=关。",
  "mapping_id": "MAP.Power.ZB.VendorB",
  "pid": "Power",
  "protocol": "zigbee",
  "default": false,
  "downlink": {"cluster": "0xFD01", "cmd": "0x10", "payload_expr": "[value?0xA5:0x5A]"}
}
```

#### mappings/zigbee/brightness_vendorB.json

```json
{
  "description": "厂商 B 私有 Brightness 实现：使用 cluster 0xFD02 attr 0x0001，原始范围 0~1000，业务侧 ×10 / ÷10 换算。",
  "mapping_id": "MAP.Brightness.ZB.VendorB",
  "pid": "Brightness",
  "protocol": "zigbee",
  "default": false,
  "downlink": {"cluster": "0xFD02", "attr": "0x0001", "write": true, "value_expr": "value*10"},
  "uplink": {"cluster": "0xFD02", "attr": "0x0001", "transform_expr": "raw/10"}
}
```

#### mappings/zigbee/swing_mode_vendorC.json

```json
{
  "description": "厂商C私有空调摆风 SwingMode 实现：cluster 0xFDD2 cmd 0x03，自定义编码 0x10~0x13。",
  "mapping_id": "MAP.SwingMode.ZB.VendorC",
  "pid": "SwingMode",
  "protocol": "zigbee",
  "default": false,
  "downlink": {"cluster": "0xFDD2", "cmd": "0x03", "payload_expr": "{\"off\":0x10,\"vertical\":0x11,\"horizontal\":0x12,\"both\":0x13}[value]"},
  "uplink": {"cluster": "0xFDD2", "attr": "0x0003", "transform_map": {"0x10": "off", "0x11": "vertical", "0x12": "horizontal", "0x13": "both"}}
}
```

#### mappings/zigbee/key_press_vendorD.json

```json
{
  "description": "厂商D私有按键事件 KeyPress：cluster 0xFDD3 cmd 0xA0，载荷首字节为按键事件类型枚举。",
  "mapping_id": "MAP.KeyPress.ZB.VendorD",
  "pid": "KeyPress",
  "protocol": "zigbee",
  "default": false,
  "uplink": {"cluster": "0xFDD3", "cmd": "0xA0", "transform_expr": "['single','double','long','long_release'][bytes[0]]"}
}
```

### 13.3 UART 标准 Mapping

帧格式：[0xAA][LEN][CMD][EP][CAP_ID_H][CAP_ID_L][DATA...][CRC8]，cap_id('Pid')占位符加载期固化。

#### mappings/uart/power_std.json

```json
{
  "description": "标准UART协议Power能力实现：帧头0xAA，控制CMD=0x10，单字节0x01/0x00表示开/关。",
  "mapping_id": "MAP.Power.UART.Std",
  "pid": "Power",
  "protocol": "uart",
  "default": true,
  "downlink": {"frame_expr": "[0xAA,0x07,0x10,ep,(cap_id('Power')>>8)&0xFF,cap_id('Power')&0xFF,value?0x01:0x00,crc8(prev)]"},
  "uplink": {"match": {"header": "0xAA", "cmd": "0x11", "cap_id": "Power"}, "parse_expr": "{ep:bytes[3], value:bytes[6]==1}"}
}
```

#### mappings/uart/brightness_std.json

```json
{
  "description": "标准UART Brightness：单字节 0~100 百分比直接传递。",
  "mapping_id": "MAP.Brightness.UART.Std",
  "pid": "Brightness",
  "protocol": "uart",
  "default": true,
  "downlink": {"frame_expr": "[0xAA,0x07,0x10,ep,(cap_id('Brightness')>>8)&0xFF,cap_id('Brightness')&0xFF,value,crc8(prev)]"},
  "uplink": {"match": {"cmd": "0x11", "cap_id": "Brightness"}, "parse_expr": "{ep:bytes[3], value:bytes[6]}"}
}
```

#### mappings/uart/color_temp_std.json

```json
{
  "description": "标准 UART ColorTemp：双字节大端 Kelvin 值直接传递。",
  "mapping_id": "MAP.ColorTemp.UART.Std",
  "pid": "ColorTemp",
  "protocol": "uart",
  "default": true,
  "downlink": {"frame_expr": "[0xAA,0x08,0x10,ep,(cap_id('ColorTemp')>>8)&0xFF,cap_id('ColorTemp')&0xFF,high(value),low(value),crc8(prev)]"},
  "uplink": {"match": {"cmd": "0x11", "cap_id": "ColorTemp"}, "parse_expr": "{ep:bytes[3], value:(bytes[6]<<8)|bytes[7]}"}
}
```

#### mappings/uart/color_rgb_std.json

```json
{
  "description": "标准 UART ColorRGB：三字节 R/G/B 顺序传递。",
  "mapping_id": "MAP.ColorRGB.UART.Std",
  "pid": "ColorRGB",
  "protocol": "uart",
  "default": true,
  "downlink": {"frame_expr": "[0xAA,0x09,0x10,ep,(cap_id('ColorRGB')>>8)&0xFF,cap_id('ColorRGB')&0xFF,value.r,value.g,value.b,crc8(prev)]"},
  "uplink": {"match": {"cmd": "0x11", "cap_id": "ColorRGB"}, "parse_expr": "{ep:bytes[3], value:{r:bytes[6],g:bytes[7],b:bytes[8]}}"}
}
```

#### mappings/uart/relay_std.json

```json
{
  "description": "标准 UART Relay：等同 Power，单字节 0x01/0x00。",
  "mapping_id": "MAP.Relay.UART.Std",
  "pid": "Relay",
  "protocol": "uart",
  "default": true,
  "downlink": {"frame_expr": "[0xAA,0x07,0x10,ep,(cap_id('Relay')>>8)&0xFF,cap_id('Relay')&0xFF,value?0x01:0x00,crc8(prev)]"},
  "uplink": {"match": {"cmd": "0x11", "cap_id": "Relay"}, "parse_expr": "{ep:bytes[3], value:bytes[6]==1}"}
}
```

#### mappings/uart/key_press_std.json

```json
{
  "description": "标准 UART KeyPress 事件：CMD=0x12 事件帧，单字节索引 0/1/2/3 对应单击/双击/长按/长释放。",
  "mapping_id": "MAP.KeyPress.UART.Std",
  "pid": "KeyPress",
  "protocol": "uart",
  "default": true,
  "uplink": {"match": {"cmd": "0x12", "cap_id": "KeyPress"}, "parse_expr": "{ep:bytes[3], value:['single','double','long','long_release'][bytes[6]]}"}
}
```

#### mappings/uart/fan_speed_std.json

```json
{
  "description": "标准 UART FanSpeed：百分比 0~100 直传。",
  "mapping_id": "MAP.FanSpeed.UART.Std",
  "pid": "FanSpeed",
  "protocol": "uart",
  "default": true,
  "downlink": {"frame_expr": "[0xAA,0x07,0x10,ep,(cap_id('FanSpeed')>>8)&0xFF,cap_id('FanSpeed')&0xFF,value,crc8(prev)]"},
  "uplink": {"match": {"cmd": "0x11", "cap_id": "FanSpeed"}, "parse_expr": "{ep:bytes[3], value:bytes[6]}"}
}
```

#### mappings/uart/curtain_position_std.json

```json
{
  "description": "标准 UART CurtainPosition：百分比 0~100 直传，无 ZigBee 极性反转问题。",
  "mapping_id": "MAP.CurtainPosition.UART.Std",
  "pid": "CurtainPosition",
  "protocol": "uart",
  "default": true,
  "downlink": {"frame_expr": "[0xAA,0x07,0x10,ep,(cap_id('CurtainPosition')>>8)&0xFF,cap_id('CurtainPosition')&0xFF,value,crc8(prev)]"},
  "uplink": {"match": {"cmd": "0x11", "cap_id": "CurtainPosition"}, "parse_expr": "{ep:bytes[3], value:bytes[6]}"}
}
```

#### mappings/uart/curtain_action_std.json

```json
{
  "description": "标准 UART CurtainAction：open=0/close=1/stop=2 命令字。",
  "mapping_id": "MAP.CurtainAction.UART.Std",
  "pid": "CurtainAction",
  "protocol": "uart",
  "default": true,
  "downlink": {"frame_expr": "[0xAA,0x07,0x10,ep,(cap_id('CurtainAction')>>8)&0xFF,cap_id('CurtainAction')&0xFF,{open:0,close:1,stop:2}[value],crc8(prev)]"}
}
```

#### mappings/uart/aircon_mode_std.json

```json
{
  "description": "标准 UART AirConMode：枚举映射 cool=1/heat=2/dry=3/fan=4/auto=5。",
  "mapping_id": "MAP.AirConMode.UART.Std",
  "pid": "AirConMode",
  "protocol": "uart",
  "default": true,
  "downlink": {"frame_expr": "[0xAA,0x07,0x10,ep,(cap_id('AirConMode')>>8)&0xFF,cap_id('AirConMode')&0xFF,{cool:1,heat:2,dry:3,fan:4,auto:5}[value],crc8(prev)]"},
  "uplink": {"match": {"cmd": "0x11", "cap_id": "AirConMode"}, "parse_expr": "{ep:bytes[3], value:[null,'cool','heat','dry','fan','auto'][bytes[6]]}"}
}
```

#### mappings/uart/target_temp_std.json

```json
{
  "description": "标准 UART TargetTemp：单字节 = 温度×2，支持 0.5°C 步进。",
  "mapping_id": "MAP.TargetTemp.UART.Std",
  "pid": "TargetTemp",
  "protocol": "uart",
  "default": true,
  "downlink": {"frame_expr": "[0xAA,0x07,0x10,ep,(cap_id('TargetTemp')>>8)&0xFF,cap_id('TargetTemp')&0xFF,round(value*2),crc8(prev)]"},
  "uplink": {"match": {"cmd": "0x11", "cap_id": "TargetTemp"}, "parse_expr": "{ep:bytes[3], value:bytes[6]/2}"}
}
```

#### mappings/uart/current_temp_std.json

```json
{
  "description": "标准 UART CurrentTemp：双字节大端 = 温度×10。",
  "mapping_id": "MAP.CurrentTemp.UART.Std",
  "pid": "CurrentTemp",
  "protocol": "uart",
  "default": true,
  "uplink": {"match": {"cmd": "0x11", "cap_id": "CurrentTemp"}, "parse_expr": "{ep:bytes[3], value:((bytes[6]<<8)|bytes[7])/10}"}
}
```

#### mappings/uart/water_temp_std.json

```json
{
  "description": "标准 UART 热水器 WaterTemp：单字节 35~75°C 直传。",
  "mapping_id": "MAP.WaterTemp.UART.Std",
  "pid": "WaterTemp",
  "protocol": "uart",
  "default": true,
  "downlink": {"frame_expr": "[0xAA,0x07,0x10,ep,(cap_id('WaterTemp')>>8)&0xFF,cap_id('WaterTemp')&0xFF,value,crc8(prev)]"},
  "uplink": {"match": {"cmd": "0x11", "cap_id": "WaterTemp"}, "parse_expr": "{ep:bytes[3], value:bytes[6]}"}
}
```

#### mappings/uart/motion_std.json

```json
{
  "description": "标准 UART PIR Motion 事件：CMD=0x12 事件帧，1=detected。",
  "mapping_id": "MAP.Motion.UART.Std",
  "pid": "Motion",
  "protocol": "uart",
  "default": true,
  "uplink": {"match": {"cmd": "0x12", "cap_id": "Motion"}, "parse_expr": "{ep:bytes[3], value:bytes[6]==1}"}
}
```

#### mappings/uart/contact_state_std.json

```json
{
  "description": "标准 UART 门窗 ContactState：1=open,0=closed。",
  "mapping_id": "MAP.ContactState.UART.Std",
  "pid": "ContactState",
  "protocol": "uart",
  "default": true,
  "uplink": {"match": {"cmd": "0x11", "cap_id": "ContactState"}, "parse_expr": "{ep:bytes[3], value:bytes[6]==1?'open':'closed'}"}
}
```

#### mappings/uart/temperature_std.json

```json
{
  "description": "标准 UART 温度上报：双字节大端 = 温度×10。",
  "mapping_id": "MAP.Temperature.UART.Std",
  "pid": "Temperature",
  "protocol": "uart",
  "default": true,
  "uplink": {"match": {"cmd": "0x11", "cap_id": "Temperature"}, "parse_expr": "{ep:bytes[3], value:((bytes[6]<<8)|bytes[7])/10}"}
}
```

#### mappings/uart/humidity_std.json

```json
{
  "description": "标准 UART 湿度上报：双字节大端 = %RH×10。",
  "mapping_id": "MAP.Humidity.UART.Std",
  "pid": "Humidity",
  "protocol": "uart",
  "default": true,
  "uplink": {"match": {"cmd": "0x11", "cap_id": "Humidity"}, "parse_expr": "{ep:bytes[3], value:((bytes[6]<<8)|bytes[7])/10}"}
}
```

#### mappings/uart/smoke_alarm_std.json

```json
{
  "description": "标准 UART 烟雾告警事件：CMD=0x12，1=报警。",
  "mapping_id": "MAP.SmokeAlarm.UART.Std",
  "pid": "SmokeAlarm",
  "protocol": "uart",
  "default": true,
  "uplink": {"match": {"cmd": "0x12", "cap_id": "SmokeAlarm"}, "parse_expr": "{ep:bytes[3], value:bytes[6]==1}"}
}
```

#### mappings/uart/sos_alarm_std.json

```json
{
  "description": "标准 UART SOS 紧急按钮事件：CMD=0x12，1=触发。",
  "mapping_id": "MAP.SosAlarm.UART.Std",
  "pid": "SosAlarm",
  "protocol": "uart",
  "default": true,
  "uplink": {"match": {"cmd": "0x12", "cap_id": "SosAlarm"}, "parse_expr": "{ep:bytes[3], value:bytes[6]==1}"}
}
```

#### mappings/uart/battery_level_std.json

```json
{
  "description": "标准 UART 电池电量 BatteryLevel：单字节 0~100 百分比直传。",
  "mapping_id": "MAP.BatteryLevel.UART.Std",
  "pid": "BatteryLevel",
  "protocol": "uart",
  "default": true,
  "uplink": {"match": {"cmd": "0x11", "cap_id": "BatteryLevel"}, "parse_expr": "{ep:bytes[3], value:bytes[6]}"}
}
```

### 13.4 UART 厂商变体 Mapping

#### mappings/uart/power_vendorE.json

```json
{
  "description": "厂商E私有UART Power实现：帧头0x55、CMD=0x20、payload 0xFF=开/0x00=关、校验XOR。",
  "mapping_id": "MAP.Power.UART.VendorE",
  "pid": "Power",
  "protocol": "uart",
  "default": false,
  "downlink": {"frame_expr": "[0x55,0x06,0x20,ep,(cap_id('Power')>>8)&0xFF,cap_id('Power')&0xFF,value?0xFF:0x00,xor(prev)]"},
  "uplink": {"match": {"header": "0x55", "cmd": "0x21", "cap_id": "Power"}, "parse_expr": "{ep:bytes[3], value:bytes[6]==0xFF}"}
}
```

## 14. 多语言包

### 14.1 i18n/zh-CN.json

```json
{
  "description": "简体中文（zh-CN）语言包：覆盖22类设备名称、原子能力名称、端点名称等所有i18n key翻译。",
  "device.light.basic": "普通灯",
  "device.light.dim": "调光灯",
  "device.light.cct": "色温灯",
  "device.light.rgbw": "全彩灯",
  "device.switch.1key": "一键开关",
  "device.switch.2key": "两键开关",
  "device.switch.3key": "三键开关",
  "device.switch.4key": "四键开关",
  "device.relay.n1": "回路1",
  "device.relay.n2": "回路2",
  "device.relay.n3": "回路3",
  "device.relay.n4": "回路4",
  "device.key.n1": "按键1",
  "device.key.n2": "按键2",
  "device.key.n3": "按键3",
  "device.key.n4": "按键4",
  "device.fan": "风扇",
  "device.curtain.double": "双开窗帘",
  "device.curtain.roller": "卷帘",
  "device.curtain.venetian": "百叶窗",
  "device.aircon": "空调",
  "device.heating": "地暖",
  "device.waterheater": "热水器",
  "device.freshair": "新风",
  "device.sensor.pir": "人体红外",
  "device.sensor.presence": "人体存在",
  "device.sensor.contact": "门窗传感器",
  "device.sensor.thp": "温湿度",
  "device.sos": "紧急按钮",
  "device.smoke": "烟雾报警器",
  "cap.power": "开关",
  "cap.brightness": "亮度",
  "cap.color_temp": "色温",
  "cap.color_rgb": "颜色",
  "cap.relay": "回路",
  "cap.key_press": "按键事件",
  "cap.key_binding": "按键绑定",
  "cap.led_indicator": "指示灯",
  "cap.curtain_position": "位置",
  "cap.curtain_action": "动作",
  "cap.curtain_angle": "角度",
  "cap.aircon_mode": "模式",
  "cap.target_temp": "设定温度",
  "cap.current_temp": "当前温度",
  "cap.motion": "移动侦测",
  "cap.presence": "人体存在",
  "cap.illuminance": "照度",
  "cap.temperature": "温度",
  "cap.humidity": "湿度",
  "cap.battery_level": "电量",
  "cap.low_battery": "低电量告警"
}
```

i18n/en-US.json、i18n/zh-TW.json 结构相同，仅翻译值不同。

## 15. 通信报文规范

报文层只用pid，不携带mapping_id、cap_id、ep。

### 15.1 控制下行 / 状态上行 / 事件 / 命令

（与V1.5相同，略，参见前述规范）

### 15.2 设备注册响应（含Mapping绑定回显，便于调试）

```json
{
  "device_id": "DEV-AAA111",
  "profile_id": "ORV.LIGHT.BASIC.VendorA01",
  "cap_mappings": {"Power": "MAP.Power.ZB.Inverse"},
  "sub_category": "Light",
  "name_i18n": "device.light.basic",
  "online": true
}
```

### 15.3 网关核心解析伪代码

```c
mapping_t* resolve_mapping(ep_map_entry_t* ep, uint16_t cap_id) {
    for (int i = 0; i < ep->n_bindings; i++) {
        if (ep->bindings[i].cap_id == cap_id)
            return mapping_pool_get(ep->bindings[i].mapping_idx);
    }
    return default_mapping_table[cap_id][ep->protocol];
}

void on_property_set(const char* device_id, json_t* params) {
    ep_map_entry_t* ep = find_endpoint(device_id);
    json_object_foreach(params, pid, value) {
        uint16_t cid = pid_to_capid(pid);
        if (!cid) { log_warn("unknown pid %s", pid); continue; }
        mapping_t* m = resolve_mapping(ep, cid);
        if (!m) { log_warn("no mapping for cap %u", cid); continue; }
        execute_mapping_downlink(m, ep, value);
    }
}
```

## 16. 落地路线与风险

### 16.1 Roadmap

| 阶段 | 周期 | 交付物 |
|------|------|--------|
| Phase 1 | 1.5 月 | CapIdMap + MappingPool + ProfileBindings + Runtime + EndpointMap |
| Phase 2 | 1 月 | 云端模板/Profile/Mapping 管理 + 差分下发 + APP 动态 UI |
| Phase 3 | 2 周 | 22 类设备模板 + 3+ 厂商变体接入测试 |
| Phase 4 | 持续 | 第三方厂商 Mapping 审核流水线（description 字段校验） |

### 16.2 风险与应对

| 风险 | 应对 |
|------|------|
| description 字段质量不一 | 云端发布期校验长度、关键词；建立模板审查 SOP |
| 同（pid, protocol）多 default | 云端构建期强制唯一性校验 |
| Profile 引用 mapping_id 不存在 | 云端发布期校验 + Runtime 兜底降级 |
| Mapping.protocol 与 Profile.protocol 不匹配 | 云端校验拒绝发布 |
| 厂商私有 cluster 与标准冲突 | 私有 cluster 限定 0xFC00+；审核流水线 |
| Mapping 池膨胀 | Flash 按需加载 + LRU |
| ProfileBindings RAM 占用 | 只存非默认覆盖 |
| CapIdMap 版本不同步 | 网关上报版本，云端差分推送 |
| 已发布（pid, cap_id）变更 | 严格规定永不变更 |
| EndpointMap/Bindings 损坏 | 双 Bank + CRC + 启动期对账 |
| 表达式安全 | 云端预编译字节码 + 沙箱执行 |

## 17. 设计闭环对照表

| 需求 | 落地点 |
|------|--------|
| ① 原子能力组合 | caps.json + Template |
| ② 同类不同型号参数差异 | Profile.overrides |
| ③ 同Cap不同厂商协议实现差异 | MappingPool多实现 + Profile.cap_mappings |
| ④ 多协议 ZigBee+UART | mappings/(zigbee,uart) |
| ⑤ 无代码新增厂商变体 | 新增Mapping JSON + 新建Profile |
| ⑥ 无代码新增设备品类 | 新增Template JSON |
| ⑦ MCU高效转换 | UART帧用cap_id + 字节码 |
| ⑧ 内存优化 | Mapping池化 + 默认零开销 + LRU |
| ⑨ N键开关 | Template多endpoint + N个device_id |
| ⑩ 按键灵活绑定 | KeyBinding结构化规则 |
| ⑪ device_id屏蔽ZB地址 | EndpointMap仅网关本地 |
| ⑫ 多语言 | name_i18n + i18n/* |
| ⑬ 报文不含ep | 每endpoint独立device_id |
| ⑭ pid↔cap_id解耦 | CapIdMap单一映射表 |
| ⑮ 复合设备 | Profile.extra_endpoints |
| ⑯ 配置可读性 | 所有JSON文件含description字段 + 云端校验 |

---
