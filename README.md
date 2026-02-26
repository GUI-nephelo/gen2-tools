# Gen2 MIFARE 魔术卡读写工具

专门为 Gen2 (UID可变) 魔术卡设计的读写工具集。

## MIFARE 魔术卡类型对比

### Gen1 (CUID) 卡

**解锁方式**: 特殊后门命令
```
1. HALT: 50 00 + CRC
2. 解锁1: 0x40 (7 bits) → 响应 0x0A
3. 解锁2: 0x43 (1 byte) → 响应 0x0A
4. 写入: A0 00 + 16字节数据
```

**特点**:
- 需要 7-bit 传输模式
- libnfc `nfc-mfclassic W` 支持此类型
- 部分 PN532 UART 驱动不支持 7-bit 传输

### Gen2 (UID可变/FUID) 卡

**解锁方式**: 无需特殊命令
```
1. 标准认证: 60 00 + KeyA(6) + UID(4) → 响应成功
2. 直接写入: A0 00 + 16字节数据
```

**特点**:
- 完全兼容标准 MIFARE 协议
- 无需特殊驱动支持
- libnfc `nfc-mfclassic W` **不支持**（会尝试 Gen1 解锁失败）

### Gen1 vs Gen2 对比

| 特性 | Gen1 (CUID) | Gen2 (UID可变) |
|------|-------------|----------------|
| 解锁命令 | 7-bit 0x40 + 0x43 | 无需 |
| 认证方式 | 解锁后无需认证 | 标准 MIFARE 认证 |
| nfc-mfclassic W | ✓ 支持 | ✗ 不支持 |
| 本工具 | ✗ 不支持 | ✓ 支持 |
| 普通读卡器兼容 | 需要 7-bit 支持 | 完全兼容 |

## MIFARE 1K 协议简介

### 存储结构

```
16 个扇区 × 4 块/扇区 × 16 字节/块 = 1024 字节

扇区 0:
  块 0: 制造商数据 [UID(4) + BCC(1) + 厂商数据(11)]  ← Gen2 可写
  块 1: 数据块
  块 2: 数据块
  块 3: Sector Trailer [KeyA(6) + Access(4) + KeyB(6)]

扇区 1-15:
  块 0-2: 数据块
  块 3: Sector Trailer
```

### 认证命令格式

```
发送: 60/61 + Block + Key(6) + UID(4)
      │      │       │        │
      │      │       │        └─ 卡片序列号
      │      │       └────────── 密钥 (6字节)
      │      └────────────────── 块号
      └───────────────────────── 60=KeyA, 61=KeyB

响应: 成功时返回 ACK
```

### 读写命令格式

```
读取: 30 + Block → 响应: 16字节数据
写入: A0 + Block + 16字节数据 → 响应: ACK
```

### Block 0 结构

```
字节 0-3:  UID (4字节)
字节 4:    BCC = UID[0] ^ UID[1] ^ UID[2] ^ UID[3]
字节 5-15: 厂商数据 (可自定义)
```

## 编译

```bash
make
```

编译后的程序在 `bin/` 目录。

## 工具说明

### nfc-mfgen2 - 主工具 (对齐 nfc-mfclassic)

功能与 `nfc-mfclassic` 相同，但专门支持 Gen2 卡。

```bash
./bin/nfc-mfgen2 f|r|w|W a|A|b|B u|U<uid> <dump.mfd> [keys.mfd]
```

参数说明:
- `f` - 格式化卡片
- `r` - 读取卡片到文件
- `w` - 写入数据区（保护 block 0-2，不修改 UID）
- `W` - 写入全部（包括 block 0，修改 UID）
- `a|A|b|B` - 使用 Key A 或 B；小写遇错停止，大写容错
- `u|U<uid>` - 使用任意 UID 或指定 UID

示例:
```bash
# 读取卡片
./bin/nfc-mfgen2 r a u card.mfd

# 写入数据区（保护 UID）
./bin/nfc-mfgen2 w a u card.mfd

# 写入全部（修改 UID）
./bin/nfc-mfgen2 W a u newcard.mfd

# 格式化卡片
./bin/nfc-mfgen2 f a u dummy.mfd
```

### gen2-block0 - 快速修改 UID

专门用于写入 Block 0，快速修改 UID。

```bash
./bin/gen2-block0 <dump.mfd>
```

示例:
```bash
# 修改 UID 为 11 22 33 44
# BCC = 11 ^ 22 ^ 33 ^ 44 = 66
printf '\x11\x22\x33\x44\x66\x08\x04\x00\x04\xe1\x74\xe7\xfa\xcf\xe1\x90' > new_uid.bin
./bin/gen2-block0 new_uid.bin
```

### gen2-data - 单块写入

写入单个数据块。

```bash
./bin/gen2-data <块号> <数据文件|hex字符串> [密钥A]
```

示例:
```bash
# 从文件写入块 4
./bin/gen2-data 4 data.bin

# 用 hex 字符串写入
./bin/gen2-data 4 "00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F"
```

## 与 nfc-mfclassic 对比

| 命令 | nfc-mfclassic | nfc-mfgen2 |
|------|---------------|------------|
| 读取 | `r a u card.mfd` | `r a u card.mfd` |
| 写入数据 | `w a u card.mfd` | `w a u card.mfd` |
| 写入 UID | `W a u card.mfd` (Gen1) | `W a u card.mfd` (Gen2) |
| 格式化 | `f A u dummy.mfd` | `f a u dummy.mfd` |

## 依赖

- libnfc 1.7+
- NFC 读卡器（ACR122U 等）

```bash
apt install libnfc-dev
make
```

## 目录结构

```
gen2-tools/
├── Makefile
├── README.md
├── src/
│   ├── nfc-mfgen2.c      # 主工具
│   ├── gen2-block0.c     # Block 0 写入
│   └── gen2-data.c       # 单块写入
├── bin/                   # 编译输出
└── old/                   # 旧版本参考
```

## 许可证

MIT License
