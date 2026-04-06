#!/bin/bash
# test_uid_change.sh - UID 修改 E2E 测试
#
# 用法: ./test_uid_change.sh
#
# 测试内容:
#   1. 使用 gen2-block0 工具修改 UID
#   2. 使用 nfc-mfgen2 W 模式修改 UID
#   3. 验证新 UID 正确写入
#   4. 验证 BCC 自动修正
#
# 注意: 需要连接 NFC 硬件和放置 Gen2 魔术卡

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
BIN_DIR="$PROJECT_ROOT/bin"
FIXTURES_DIR="$SCRIPT_DIR/../fixtures"

BLOCK0_FILE="/tmp/test_new_block0.bin"

echo "=== UID 修改 E2E 测试 ==="
echo "项目根目录: $PROJECT_ROOT"
echo ""

# 检查工具
if [ ! -x "$BIN_DIR/gen2-block0" ] || [ ! -x "$BIN_DIR/nfc-mfgen2" ]; then
    echo "错误: 工具不存在"
    echo "请先运行: make"
    exit 1
fi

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

echo ">>> 准备测试数据"
# 生成新的 Block 0 数据 (UID: DE AD BE EF, BCC: 42)
# DE ^ AD ^ BE ^ EF = 42
NEW_UID="DE AD BE EF"
CALC_BCC=$(printf "%02x" $((0xDE ^ 0xAD ^ 0xBE ^ 0xEF)))
echo "    新 UID: $NEW_UID"
echo "    计算 BCC: $CALC_BCC"

# 创建 Block 0 文件
# UID[4] + BCC[1] + 其他[11]
printf '\xDE\xAD\xBE\xEF' > "$BLOCK0_FILE"
printf "\\x$CALC_BCC" >> "$BLOCK0_FILE"
printf '\x08\x04\x00\x62\x63\x64\x65\x66\x67\x68\x69' >> "$BLOCK0_FILE"

echo "    Block 0 数据:"
xxd -l 16 "$BLOCK0_FILE" 2>/dev/null || hexdump -C -n 16 "$BLOCK0_FILE"
echo ""

echo ">>> 测试 1: 使用 gen2-block0 修改 UID"
echo "    命令: gen2-block0 $BLOCK0_FILE"
echo ""
echo "    请放置 Gen2 卡片..."
read -p "    按 Enter 继续... " -r

"$BIN_DIR/gen2-block0" "$BLOCK0_FILE"
RESULT=$?

if [ $RESULT -eq 0 ]; then
    run_test "gen2-block0 执行成功" 0

    # 等待卡片重新激活
    sleep 1

    # 读取验证
    echo ""
    echo "    验证新 UID..."
    # 使用 nfc-mfgen2 读取前 4 字节
    TEMP_READ="/tmp/test_uid_verify.mfd"
    "$BIN_DIR/nfc-mfgen2" r a u "$TEMP_READ" 2>/dev/null

    if [ -f "$TEMP_READ" ]; then
        READ_UID=$(xxd -p -l 4 "$TEMP_READ" 2>/dev/null | tr -d '\n')
        EXPECTED_UID="deadbeef"

        echo "    期望 UID: $EXPECTED_UID"
        echo "    读取 UID: $READ_UID"

        if [ "$READ_UID" = "$EXPECTED_UID" ]; then
            run_test "UID 验证成功" 0
        else
            run_test "UID 验证成功" 1
        fi
        rm -f "$TEMP_READ"
    fi
else
    run_test "gen2-block0 执行成功" 1
    echo ""
    echo "注意: 执行失败可能是因为:"
    echo "  - 未连接 NFC 读卡器"
    echo "  - 未放置 Gen2 卡片"
    echo "  - 卡片不是 Gen2 魔术卡"
fi

echo ""
echo ">>> 测试 2: 使用 nfc-mfgen2 W 模式修改 UID"
echo "    准备另一个 UID: AA BB CC DD"

# 创建完整的转储文件
DUMP_FILE="/tmp/test_full_dump.bin"

# Block 0: 新 UID
printf '\xAA\xBB\xCC\xDD' > "$DUMP_FILE"
printf '\x66' >> "$DUMP_FILE"  # BCC = AA^BB^CC^DD = 66
printf '\x08\x04\x00\x62\x63\x64\x65\x66\x67\x68\x69' >> "$DUMP_FILE"

# Block 1-62: 填充
for i in {1..62}; do
    printf '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00' >> "$DUMP_FILE"
done

# Block 63: Sector Trailer
printf '\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x07\x80\x69\xFF\xFF\xFF\xFF\xFF\xFF' >> "$DUMP_FILE"

echo "    转储文件大小: $(stat -c%s "$DUMP_FILE" 2>/dev/null || stat -f%z "$DUMP_FILE") bytes"
echo ""
read -p "    按 Enter 继续... " -r

"$BIN_DIR/nfc-mfgen2" W a u "$DUMP_FILE"
RESULT=$?

if [ $RESULT -eq 0 ]; then
    run_test "nfc-mfgen2 W 模式执行成功" 0

    # 等待卡片重新激活
    sleep 1

    # 读取验证
    echo ""
    echo "    验证新 UID..."
    TEMP_READ="/tmp/test_uid_verify2.mfd"
    "$BIN_DIR/nfc-mfgen2" r a u "$TEMP_READ" 2>/dev/null

    if [ -f "$TEMP_READ" ]; then
        READ_UID=$(xxd -p -l 4 "$TEMP_READ" 2>/dev/null | tr -d '\n')
        EXPECTED_UID="aabbccdd"

        echo "    期望 UID: $EXPECTED_UID"
        echo "    读取 UID: $READ_UID"

        if [ "$READ_UID" = "$EXPECTED_UID" ]; then
            run_test "W 模式 UID 验证成功" 0
        else
            run_test "W 模式 UID 验证成功" 1
        fi
        rm -f "$TEMP_READ"
    fi
else
    run_test "nfc-mfgen2 W 模式执行成功" 1
fi

echo ""
echo ">>> 测试 3: BCC 自动修正"
echo "    准备 BCC 错误的文件..."

# 创建 BCC 错误的文件 (UID: 11 22 33 44, BCC: FF - 错误)
BAD_BCC_FILE="/tmp/test_bad_bcc.bin"
printf '\x11\x22\x33\x44' > "$BAD_BCC_FILE"
printf '\xFF' >> "$BAD_BCC_FILE"  # 错误的 BCC
printf '\x08\x04\x00\x62\x63\x64\x65\x66\x67\x68\x69' >> "$BAD_BCC_FILE"

# 填充剩余块
for i in {1..63}; do
    printf '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00' >> "$BAD_BCC_FILE"
done

echo "    错误 BCC: FF, 正确 BCC: 66"
echo "    nfc-mfgen2 W 应自动修正 BCC"
echo ""
read -p "    按 Enter 继续... " -r

"$BIN_DIR/nfc-mfgen2" W a u "$BAD_BCC_FILE" 2>&1 | tee /tmp/test_bcc_output.txt
RESULT=$?

# 检查是否显示 BCC 修正消息
if grep -q "BCC fix" /tmp/test_bcc_output.txt; then
    run_test "BCC 自动修正消息显示" 0
else
    run_test "BCC 自动修正消息显示" 1
fi

if [ $RESULT -eq 0 ]; then
    run_test "BCC 修正后写入成功" 0
else
    run_test "BCC 修正后写入成功" 1
fi

# 清理
rm -f "$BLOCK0_FILE" "$DUMP_FILE" "$BAD_BCC_FILE" /tmp/test_bcc_output.txt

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
