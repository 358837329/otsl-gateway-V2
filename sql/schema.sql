-- OTSL Gateway Database Schema
-- Version: 1.0
-- Tables: OTSL config (cap, cap_id_map, template, profile, mapping)
--         Runtime (endpoint, device_binding, devices, device_states,
--                  pending_sync_changes, home_devices, home_device_states,
--                  scenes, security_settings)

-- ============================================================
-- OTSL Config Tables (loaded from JSON, cached in DB)
-- ============================================================

CREATE TABLE IF NOT EXISTS cap (
    cap_id          INTEGER PRIMARY KEY,
    pid             TEXT    NOT NULL UNIQUE,
    type            TEXT    NOT NULL,     -- 'property', 'event', 'command'
    access          TEXT    NOT NULL,     -- 'r', 'rw'
    data_type       TEXT    NOT NULL,
    range_json      TEXT,                 -- JSON: {"min":..., "max":...}
    unit            TEXT,
    desc_i18n       TEXT,
    extra_json      TEXT                  -- JSON: other fields
);

CREATE TABLE IF NOT EXISTS cap_id_map (
    pid             TEXT    PRIMARY KEY,
    cap_id          INTEGER NOT NULL UNIQUE
);
CREATE INDEX IF NOT EXISTS idx_cap_id_map_cap_id ON cap_id_map(cap_id);

CREATE TABLE IF NOT EXISTS template (
    template_id     TEXT    PRIMARY KEY,
    category        TEXT    NOT NULL,
    name_i18n       TEXT,
    icon            TEXT,
    power           TEXT    DEFAULT 'wired',
    description     TEXT    NOT NULL,
    endpoints_json  TEXT    NOT NULL,      -- JSON array of endpoints
    default_binding_json TEXT
);

CREATE TABLE IF NOT EXISTS profile (
    profile_id      TEXT    PRIMARY KEY,
    based_on        TEXT    NOT NULL,      -- template_id
    model           TEXT    NOT NULL,
    manufacturer    TEXT    NOT NULL,
    protocol        TEXT    NOT NULL,      -- 'zigbee', 'uart'
    description     TEXT    NOT NULL,
    overrides_json  TEXT,                  -- JSON
    cap_mappings_json TEXT,                -- JSON: pid -> {mapping_id: "..."}
    extra_endpoints_json TEXT             -- JSON
);

CREATE TABLE IF NOT EXISTS mapping (
    mapping_id      TEXT    PRIMARY KEY,
    pid             TEXT    NOT NULL,
    protocol        TEXT    NOT NULL,      -- 'zigbee', 'uart'
    is_default      INTEGER NOT NULL DEFAULT 0,
    description     TEXT    NOT NULL,
    downlink_json   TEXT,                  -- JSON
    uplink_json     TEXT                   -- JSON
);
CREATE INDEX IF NOT EXISTS idx_mapping_pid_proto ON mapping(pid, protocol);
CREATE UNIQUE INDEX IF NOT EXISTS idx_mapping_default ON mapping(pid, protocol, is_default)
    WHERE is_default = 1;

-- ============================================================
-- Runtime Tables
-- ============================================================

CREATE TABLE IF NOT EXISTS endpoint (
    device_id       TEXT    PRIMARY KEY,
    zb_short_addr   INTEGER DEFAULT 0,
    ieee_addr       INTEGER DEFAULT 0,
    endpoint        INTEGER NOT NULL DEFAULT 1,
    profile_ref     INTEGER DEFAULT 0,
    protocol        INTEGER NOT NULL DEFAULT 0,  -- 0=zigbee, 1=uart
    n_bindings      INTEGER DEFAULT 0
);

CREATE TABLE IF NOT EXISTS device_binding (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    device_id       TEXT    NOT NULL,
    cap_id          INTEGER NOT NULL,
    mapping_idx     INTEGER NOT NULL DEFAULT 0,
    FOREIGN KEY (device_id) REFERENCES endpoint(device_id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_device_binding_device ON device_binding(device_id, cap_id);

-- Local devices (directly connected to this gateway)
CREATE TABLE IF NOT EXISTS devices (
    device_id       TEXT    PRIMARY KEY,
    product_key     TEXT    NOT NULL,
    profile_id      TEXT,
    protocol        TEXT    NOT NULL,      -- 'zigbee', 'uart'
    endpoint        INTEGER DEFAULT 1,
    fw_version      TEXT,
    online          INTEGER DEFAULT 0,
    last_seen       INTEGER,              -- Unix timestamp (seconds)
    created_at      INTEGER DEFAULT (strftime('%s','now')),
    updated_at      INTEGER DEFAULT (strftime('%s','now'))
);

CREATE TABLE IF NOT EXISTS device_states (
    device_id       TEXT    NOT NULL,
    pid             TEXT    NOT NULL,
    value           TEXT    NOT NULL,      -- JSON string
    updated_at      INTEGER NOT NULL,
    PRIMARY KEY (device_id, pid),
    FOREIGN KEY (device_id) REFERENCES devices(device_id) ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS pending_sync_changes (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    device_id       TEXT    NOT NULL,
    pid             TEXT,
    operation       TEXT    NOT NULL,       -- 'set', 'online', 'offline'
    value           TEXT,
    timestamp       INTEGER NOT NULL,      -- Unix milliseconds
    synced          INTEGER DEFAULT 0,
    FOREIGN KEY (device_id) REFERENCES devices(device_id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_pending_sync_synced ON pending_sync_changes(synced);
CREATE INDEX IF NOT EXISTS idx_pending_sync_device ON pending_sync_changes(device_id);

-- Home devices (other gateways in the same home)
CREATE TABLE IF NOT EXISTS home_devices (
    device_id       TEXT    PRIMARY KEY,
    gateway_id      TEXT    NOT NULL,       -- owning gateway ID
    product_key     TEXT,
    profile_id      TEXT,
    protocol        TEXT,
    online          INTEGER DEFAULT 0,
    last_seen       INTEGER,
    last_updated    INTEGER NOT NULL        -- milliseconds timestamp
);
CREATE INDEX IF NOT EXISTS idx_home_devices_gateway ON home_devices(gateway_id);

CREATE TABLE IF NOT EXISTS home_device_states (
    device_id       TEXT    NOT NULL,
    pid             TEXT    NOT NULL,
    value           TEXT    NOT NULL,
    updated_at      INTEGER NOT NULL,
    PRIMARY KEY (device_id, pid),
    FOREIGN KEY (device_id) REFERENCES home_devices(device_id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_home_states_device ON home_device_states(device_id);

-- Scenes (local cache)
CREATE TABLE IF NOT EXISTS scenes (
    scene_id        TEXT    PRIMARY KEY,
    name            TEXT    NOT NULL,
    actions         TEXT    NOT NULL,       -- JSON array
    version         INTEGER DEFAULT 1,
    updated_at      INTEGER
);

-- Security center
CREATE TABLE IF NOT EXISTS security_settings (
    key             TEXT    PRIMARY KEY,
    value           TEXT    NOT NULL
);
