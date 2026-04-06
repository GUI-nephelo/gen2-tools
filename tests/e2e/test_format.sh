#!/bin/bash
# test_format.sh - 格式化卡片 E2E 测试
#
# 用法: ./test_format.sh
#
# 测试内容:
#   1. 格式化卡片
#   2. 验证数据块被清空 (全 0x00)
#   3. 验证 Sector Trailer 保持正确格式
#
# 注意: 需要连接 NFC 硬件和放置 Gen2 魔术卡

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
BIN_DIR="$PROJECT_ROOT/bin"

READ_BACK="/tmp/test_format_verify.mfd"

echo "=== 格式化卡片 E2E 测试 ==="
echo "项目根目录: $PROJECT_ROOT"
echo ""

# 检查工具
if [ ! -x "$BIN_DIR/nfc-mfgen2" ]; then
    echo "错误: nfc-mfgen2 不存在"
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

echo "=========================================="
echo "  警告: 此测试将清空卡片上的所有数据!"
echo "=========================================="
echo ""
read -p "  确认继续? (y/N) " -r
if [[ ! $REPLY =~ ^[Yy]$ ]]; then
    echo "测试已取消"
    exit 0
fi

echo ""
echo ">>> 测试 1: 格式化卡片"
echo "    命令: nfc-mfgen2 f a u dummy.mfd"
"$BIN_DIR/nfc-mfgen2" f a u /dev/null
RESULT=$?

if [ $RESULT -eq 0 ]; then
    run_test "格式化命令执行成功" 0

    echo ""
    echo ">>> 测试 2: 验证格式化结果"
    echo "    读取卡片验证..."
    "$BIN_DIR/nfc-mfgen2" r a u "$READ_BACK"

    if [ $? -eq 0 ] && [ -f "$READ_BACK" ]; then
        # 验证数据块 (非 trailer 块) 应为全 0
        echo ""
        echo "    检查数据块..."

        # Block 1 应为全 0
        BLOCK1=$(xxd -s 16 -l 16 -p "$READ_BACK" 2>/dev/null | tr -d '\n')
        if [ "$BLOCK1" = "00000000000000000000000000000000" ]; then
            run_test "Block 1 已清空" 0
        else
            run_test "Block 1 已清空" 1
            echo "    实际值: $BLOCK1"
        fi

        # Block 2 应为全 0
        BLOCK2=$(xxd -s 32 -l 16 -p "$READ_BACK" 2>/dev/null | tr -d '\n')
        if [ "$BLOCK2" = "00000000000000000000000000000000" ]; then
            run_test "Block 2 已清空" 0
        else
            run_test "Block 2 已清空" 1
        fi

        # 验证 Sector Trailer 格式
        echo ""
        echo "    检查 Sector Trailer..."

        # Block 3 (Sector 0 Trailer) 结构: KeyA(6) + Access(4) + KeyB(6)
        TRAILER=$(xxd -s 48 -l 16 -p "$READ_BACK" 2>/dev/null | tr -d '\n')
        EXPECTED_TRAILER="ffffffffffff0788069ffffffffffff"

        # 检查 KeyA 和 KeyB 为默认值 (FF)
        KEY_A="${TRAILER:0:12}"
        KEY_B="${TRAILER:20:12}"

        if [ "$KEY_A" = "ffffffffffff" ]; then
            run_test "Sector 0 KeyA = FFFFFFFFFFFF" 0
        else
            run_test "Sector 0 KeyA = FFFFFFFFFFFF" 1
            echo "    实际值: $KEY_A"
        fi

        if [ "$KEY_B" = "ffffffffffff" ]; then
            run_test "Sector 0 KeyB = FFFFFFFFFFFF" 0
        else
            run_test "Sector 0 KeyB = FFFFFFFFFFFF" 1
            echo "    实际值: $KEY_B"
        fi

        # 显示格式化后的 Block 0
        echo ""
        echo "    Block 0 内容:"
        xxd -l 16 "$READ_BACK" 2>/dev/null || hexdump -C -n 16 "$READ_BACK"

        rm -f "$READ_BACK"
    else
        run_test "读取验证卡片" 1
    fi
else
    run_test "格式化命令执行成功" 1
    echo ""
    echo "注意: 格式化失败可能是因为:"
    echo "  - 未连接 NFC 读卡器"
    echo "  - 未放置卡片"
    echo "  - 卡片被写保护"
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
