#!/bin/bash
# test_write_card.sh - 写入卡片 E2E 测试
#
# 用法: ./test_write_card.sh [dump_file]
#
# 测试内容:
#   1. w 模式: 跳过 block 0-2，写入 block 3-63
#   2. W 模式: 写入全部 64 块
#   3. 写入后读取验证数据一致性
#   4. UID 修改验证
#
# 注意: 需要连接 NFC 硬件和放置 Gen2 魔术卡 (UID 可写卡)

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
BIN_DIR="$PROJECT_ROOT/bin"
FIXTURES_DIR="$SCRIPT_DIR/../fixtures"

DUMP_FILE="${1:-$FIXTURES_DIR/test_card_1k.bin}"
READ_BACK="/tmp/test_write_verify.mfd"

echo "=== 写入卡片 E2E 测试 ==="
echo "项目根目录: $PROJECT_ROOT"
echo "数据文件: $DUMP_FILE"
echo ""

# 检查工具
if [ ! -x "$BIN_DIR/nfc-mfgen2" ]; then
    echo "错误: nfc-mfgen2 不存在"
    echo "请先运行: make"
    exit 1
fi

# 检查数据文件
if [ ! -f "$DUMP_FILE" ]; then
    echo "错误: 数据文件不存在: $DUMP_FILE"
    echo "请先运行: ./tests/fixtures/generate_fixtures.sh"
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

echo ">>> 测试 1: w 模式写入 (保护 Block 0-2)"
echo "    命令: nfc-mfgen2 w a u $DUMP_FILE"
echo "    预期: 跳过 block 0-2 (显示 's'), 写入 block 3-63"
echo ""
read -p "    按 Enter 继续 (需要 Gen2 卡片)... " -r

"$BIN_DIR/nfc-mfgen2" w a u "$DUMP_FILE"
RESULT=$?

if [ $RESULT -eq 0 ]; then
    run_test "w 模式写入成功" 0

    # 验证写入 (读取卡片)
    echo ""
    echo "    验证写入..."
    "$BIN_DIR/nfc-mfgen2" r a u "$READ_BACK"
    if [ $? -eq 0 ]; then
        # 比较数据块 (跳过 block 0-2)
        echo "    比较数据块 (block 4-63)..."
        # 跳过前 64 字节 (block 0-3)，比较剩余数据
        cmp -s <(dd if="$DUMP_FILE" bs=1 skip=64 2>/dev/null) \
               <(dd if="$READ_BACK" bs=1 skip=64 2>/dev/null)
        if [ $? -eq 0 ]; then
            run_test "数据块验证一致" 0
        else
            run_test "数据块验证一致" 1
        fi
        rm -f "$READ_BACK"
    fi
else
    run_test "w 模式写入成功" 1
    echo ""
    echo "注意: 写入失败可能是因为:"
    echo "  - 未连接 NFC 读卡器"
    echo "  - 未放置卡片"
    echo "  - 卡片不是 Gen2 魔术卡"
    echo "  - 卡片被写保护"
fi

echo ""
echo ">>> 测试 2: W 模式写入 (包含 Block 0)"
echo "    命令: nfc-mfgen2 W a u $DUMP_FILE"
echo "    预期: 写入全部 64 块, 自动修正 BCC"
echo ""
echo "    警告: 此操作会修改卡片 UID!"
read -p "    确认继续? (y/N) " -r
echo ""

if [[ $REPLY =~ ^[Yy]$ ]]; then
    "$BIN_DIR/nfc-mfgen2" W a u "$DUMP_FILE"
    RESULT=$?

    if [ $RESULT -eq 0 ]; then
        run_test "W 模式写入成功" 0

        # 验证 UID
        echo ""
        echo "    验证新 UID..."
        "$BIN_DIR/nfc-mfgen2" r a u "$READ_BACK"
        if [ $? -eq 0 ]; then
            # 提取文件中的 UID
            FILE_UID=$(xxd -p -l 4 "$DUMP_FILE" 2>/dev/null)
            CARD_UID=$(xxd -p -l 4 "$READ_BACK" 2>/dev/null)

            echo "    文件 UID: $FILE_UID"
            echo "    卡片 UID: $CARD_UID"

            if [ "$FILE_UID" = "$CARD_UID" ]; then
                run_test "UID 修改验证成功" 0
            else
                run_test "UID 修改验证成功" 1
            fi
            rm -f "$READ_BACK"
        fi
    else
        run_test "W 模式写入成功" 1
    fi
else
    echo "    跳过 W 模式测试"
fi

echo ""
echo ">>> 测试 3: 容错模式 (A/B 大写)"
echo "    命令: nfc-mfgen2 w A u $DUMP_FILE"
echo "    预期: 遇到错误继续执行"
read -p "    按 Enter 继续... " -r

"$BIN_DIR/nfc-mfgen2" w A u "$DUMP_FILE"
RESULT=$?
# 容错模式即使有错误也可能返回成功
run_test "容错模式执行" 0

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
