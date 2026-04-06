# gen2-tools 测试文档

## 概述

本文档描述 gen2-tools 测试套件，包括单元测试、集成测试和端到端 (E2E) 测试。

## 测试目录结构

```
tests/
├── unit/
│   ├── test_helpers.c       # 辅助函数单元测试
│   └── run_unit_tests.sh
├── integration/
│   ├── test_cli.c             # 命令行参数测试
│   └── run_integration_tests.sh
├── e2e/
│   ├── test_read_card.sh    # 读取卡片 E2E 测试
│   ├── test_write_card.sh   # 写入卡片 E2e 测试
│   ├── test_format.sh       # 格式化 E2E 测试
│   ├── test_uid_change.sh  # UID 修改 E2E 测试
│   ├── test_compare_tools.sh # 工具对比测试
│   └── run_e2e_tests.sh
├── fixtures/
│   ├── generate_fixtures.sh  # 生成测试数据
│   ├── block0_valid.bin       # 有效 Block 0
    │   ├── block0_invalid_bcc.bin # BCC 错误 Block 0
    ├── data_16_zero.bin       # 16 字节全 0
    ├── data_16_ff.bin         # 16 字节全 FF
    └── sector_trailer.bin    # 标准 Trailer
```

---

## 快速开始

### 运行单元测试
```bash
make test-unit
```

### 运行集成测试
```bash
make test-integration
```

### 运行 E2E 测试 (需要 NFC 硬件)
```bash
./tests/e2e/run_e2e_tests.sh
```

### 使用 Makefile
```bash
# 运行所有测试 (不需要硬件)
make test

# 运行 E2E 测试 (需要硬件)
make test-e2e

# 生成测试数据
make test-fixtures

# 完整测试流程
make test-all
```

---

## 测试分层

### 1. 单元测试 (无硬件依赖)
测试辅助函数和 Bcc 计算：
包括:
- `gen2_get_sector()`: 块号到扇区号转换
- `gen2_is_trailer()`: Sector Trailer 判断
- `gen2_is_first_block()`: 扇区首块判断
- `gen2_calc_bcc()`: BCC 校验计算
- `gen2_strerror()`: 错误码转字符串

### 2. 集成测试 (Mock NFC)
测试命令行解析和流程控制：
包括:
- 无参数调用用的用法提示
- 无效模式的错误处理
- 缺少参数的错误处理

### 3. 端到端测试 (需要硬件)
完整读写流程验证
包括:
- 读取卡片到文件
- w/W 模式写入验证
- 格式化功能验证
- UID 修改验证
- 与 nfc-mfclassic 对比

---

## 发布检查清单

- [x] 所有测试文件编译通过
- [x] 测试数据生成
- [x] Makefile 更新支持测试目标
- [x] 编写测试文档 (本文件)

---

## 测试 Fixtures

| 文件 | 大小 | 说明 |
|------|-----|------|
| block0_valid.bin | 16 | 有效 Block 0 (UID=11223344, BCC=44) |
| block0_invalid_bcc.bin | 16 | BCC 错误 Block 0 (UID=11223344, BCC=FF) |
| data_16_zero.bin | 16 | 16 字节全 0x00 |
| data_16_ff.bin | 16 | 16 字节全 0xFF |
| sector_trailer.bin | 16 | 标准 Sector Trailer |
| test_card_1k.bin | 1024 | 完整 1K 卡片数据 |
| keys_file.bin | 256 | 密钥文件 (16 个扇区) |

---

## 验证方法

```bash
# 编译测试
make clean && make test

# 单元测试
./tests/unit/run_unit_tests.sh

# 集成测试
./tests/integration/run_integration_tests.sh

# E2E 测试 (需要 NFC 硬件)
./tests/e2e/run_e2e_tests.sh

# 对比验证
使用 nfc-mfclassic 作为参考工具
```
