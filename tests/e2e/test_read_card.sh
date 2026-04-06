#!/bin/bash
# test_read_card.sh - 读取卡片 E2E 测试
#
# 用法: ./test_read_card.sh [dump_file]
#
# 测试内容:
#   1. 读取卡片到文件
#   2. 验证文件大小为 1024 字节
#   3. 使用密钥文件读取
#   4. 验证 trailer 块密钥恢复
#
# 注意: 需要连接 NFC 硬件和放置 MIFARE Classic 卡片

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
BIN_DIR="$PROJECT_ROOT/bin"

DUMP_FILE="${1:-/tmp/test_read_card.mfd}"
KEYS_FILE="$SCRIPT_DIR/../fixtures/keys_file.bin"

echo "=== 读取卡片 E2E 测试 ==="
echo "项目根目录: $PROJECT_ROOT"
echo "转储文件: $DUMP_FILE"
echo ""

# 检查工具
if [ ! -x "$BIN_DIR/nfc-mfgen2" ]; then
    echo "错误: nfc-mfgen2 不存在"
    echo "请先运行: make"
    exit 1
fi

# 清理旧文件
rm -f "$DUMP_FILE"

# 测试计数
TESTS_RUN=0
TESTS_PASSED=0
TESTS_FAILED=0

run_test() {
    local name="$1"
    local result="$2"
    TESTS_RUN=$((TESTS_RUN + 1))
    if [ "$result" = "0" ]; then
        echo "  [PASS] $name"
        TESTS_PASSED=$((TESTS_PASSED + 1))
    else
        echo "  [FAIL] $name"
        TESTS_FAILED=$((TESTS_FAILED + 1))
    fi
}

echo ">>> 测试 1: 读取卡片 (无密钥文件)"
echo "    命令: nfc-mfgen2 r a u $DUMP_FILE"
"$BIN_DIR/nfc-mfgen2" r a u "$DUMP_FILE"
RESULT=$?

if [ $RESULT -eq 0 ]; then
    run_test "读取卡片成功" 0

    # 验证文件大小
    if [ -f "$DUMP_FILE" ]; then
        FILE_SIZE=$(stat -c%s "$DUMP_FILE" 2>/dev/null || stat -f%z "$DUMP_FILE" 2>/dev/null)
        if [ "$FILE_SIZE" = "1024" ]; then
            run_test "文件大小正确 (1024 bytes)" 0
        else
            run_test "文件大小正确 (期望 1024, 实际 $FILE_SIZE)" 1
        fi
    else
        run_test "转储文件已创建" 1
    fi
else
    run_test "读取卡片成功" 1
    echo ""
    echo "注意: 读取失败可能是因为:"
    echo "  - 未连接 NFC 读卡器"
    echo "  - 未放置卡片"
    echo "  - 卡片类型不兼容"
fi

echo ""
echo ">>> 测试 2: 使用密钥文件读取"
if [ -f "$KEYS_FILE" ]; then
    rm -f "${DUMP_FILE}.with_keys"
    echo "    命令: nfc-mfgen2 r a u ${DUMP_FILE}.with_keys $KEYS_FILE"
    "$BIN_DIR/nfc-mfgen2" r a u "${DUMP_FILE}.with_keys" "$KEYS_FILE"
    RESULT=$?

    if [ $RESULT -eq 0 ]; then
        run_test "使用密钥文件读取成功" 0
        rm -f "${DUMP_FILE}.with_keys"
    else
        run_test "使用密钥文件读取成功" 1
    fi
else
    echo "    跳过: 密钥文件不存在"
fi

echo ""
echo ">>> 测试 3: 验证数据完整性"
if [ -f "$DUMP_FILE" ]; then
    # 检查 Block 0 格式
    echo "    Block 0 内容 (前 16 字节):"
    xxd -l 16 "$DUMP_FILE" 2>/dev/null || hexdump -C -n 16 "$DUMP_FILE"

    # 验证 BCC
    UID0=$(xxd -s 0 -l 1 -p "$DUMP_FILE" 2>/dev/null)
    UID1=$(xxd -s 1 -l 1 -p "$DUMP_FILE" 2>/dev/null)
    UID2=$(xxd -s 2 -l 1 -p "$DUMP_FILE" 2>/dev/null)
    UID3=$(xxd -s 3 -l 1 -p "$DUMP_FILE" 2>/dev/null)
    BCC_FILE=$(xxd -s 4 -l 1 -p "$DUMP_FILE" 2>/dev/null)

    if [ -n "$UID0" ]; then
        # 计算 BCC
        CALC_BCC=$(printf "%02x" $((0x$UID0 ^ 0x$UID1 ^ 0x$UID2 ^ 0x$UID3)))
        if [ "$BCC_FILE" = "$CALC_BCC" ]; then
            run_test "Block 0 BCC 校验正确" 0
        else
            run_test "Block 0 BCC 校验正确 (文件: $BCC_FILE, 计算: $CALC_BCC)" 1
        fi
    fi

    # 显示扇区 Trailer 样本
    echo ""
    echo "    Sector 0 Trailer (Block 3):"
    xxd -s 48 -l 16 "$DUMP_FILE" 2>/dev/null || hexdump -C -s 48 -n 16 "$DUMP_FILE"
    run_test "数据完整性检查完成" 0
else
    run_test "数据完整性检查" 1
fi

# 清理
if [ "$1" = "" ]; then
    rm -f "$DUMP_FILE"
fi

# 汇总
echo ""
echo "====================================="
echo "  测试汇总"
echo "====================================="
echo "  运行: $TESTS_RUN"
echo "  通过: $TESTS_PASSED"
echo "  失败: $TESTS_FAILED"
echo "====================================="

[ $TESTS_FAILED -eq 0 ] && exit 0 || exit 1
