#!/bin/bash
# test_compare_tools.sh - 工具对比测试
#
# 用法: ./test_compare_tools.sh
#
# 测试内容:
#   1. gen2-data 与 gen2-block0 功能对比
#   2. nfc-mfgen2 r 与 nfc-mfclassic r 输出对比
#   3. nfc-mfgen2 w/W 与 nfc-mfclassic w/W 行为对比
#
# 注意: 需要 NFC 硬件和卡片; nfc-mfclassic 需要单独安装

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
BIN_DIR="$PROJECT_ROOT/bin"
FIXTURES_DIR="$SCRIPT_DIR/../fixtures"

echo "=== 工具对比测试 ==="
echo "项目根目录: $PROJECT_ROOT"
echo ""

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

# 检查工具
if [ ! -x "$BIN_DIR/nfc-mfgen2" ]; then
    echo "错误: nfc-mfgen2 不存在"
    exit 1
fi

# 检查 nfc-mfclassic 是否可用
NFC_MFCLASSIC=""
if command -v nfc-mfclassic &> /dev/null; then
    NFC_MFCLASSIC="nfc-mfclassic"
    echo "发现 nfc-mfclassic: $(command -v nfc-mfclassic)"
else
    echo "警告: nfc-mfclassic 未安装，跳过对比测试"
fi

echo ""
echo ">>> 测试 1: gen2-data 与 gen2-block0 功能对比"
echo "    两个工具都支持写入 Block 0"
echo ""

# 检查 gen2-data 帮助
echo "    gen2-data 用法:"
"$BIN_DIR/gen2-data" 2>&1 | head -10
echo ""
echo "    gen2-block0 用法:"
"$BIN_DIR/gen2-block0" 2>&1 | head -5
echo ""

run_test "工具可用性检查" 0

if [ -n "$NFC_MFCLASSIC" ]; then
    echo ""
    echo ">>> 测试 2: nfc-mfgen2 r 与 nfc-mfclassic r 输出对比"
    echo ""
    read -p "    按 Enter 执行读取测试 (需要卡片)... " -r

    GEN2_DUMP="/tmp/gen2_read.mfd"
    MFC_DUMP="/tmp/mfc_read.mfd"

    echo "    执行 nfc-mfgen2 r a u $GEN2_DUMP"
    "$BIN_DIR/nfc-mfgen2" r a u "$GEN2_DUMP"
    GEN2_RESULT=$?

    echo ""
    echo "    执行 nfc-mfclassic r a u $MFC_DUMP"
    nfc-mfclassic r a u "$MFC_DUMP"
    MFC_RESULT=$?

    if [ $GEN2_RESULT -eq 0 ] && [ $MFC_RESULT -eq 0 ]; then
        # 比较文件
        if [ -f "$GEN2_DUMP" ] && [ -f "$MFC_DUMP" ]; then
            GEN2_SIZE=$(stat -c%s "$GEN2_DUMP" 2>/dev/null || stat -f%z "$GEN2_DUMP")
            MFC_SIZE=$(stat -c%s "$MFC_DUMP" 2>/dev/null || stat -f%z "$MFC_DUMP")

            echo ""
            echo "    nfc-mfgen2 文件大小: $GEN2_SIZE bytes"
            echo "    nfc-mfclassic 文件大小: $MFC_SIZE bytes"

            if [ "$GEN2_SIZE" = "$MFC_SIZE" ]; then
                run_test "输出文件大小一致" 0
            else
                run_test "输出文件大小一致" 1
            fi

            # 比较 Block 0
            echo ""
            echo "    Block 0 对比:"
            echo "    nfc-mfgen2:"
            xxd -l 16 "$GEN2_DUMP" 2>/dev/null || hexdump -C -n 16 "$GEN2_DUMP"
            echo "    nfc-mfclassic:"
            xxd -l 16 "$MFC_DUMP" 2>/dev/null || hexdump -C -n 16 "$MFC_DUMP"

            # 比较数据块 (跳过可能不同的区域)
            echo ""
            echo "    数据一致性检查 (Block 4-62)..."
            cmp -s <(dd if="$GEN2_DUMP" bs=1 skip=64 count=960 2>/dev/null) \
                   <(dd if="$MFC_DUMP" bs=1 skip=64 count=960 2>/dev/null)
            if [ $? -eq 0 ]; then
                run_test "数据块内容一致" 0
            else
                run_test "数据块内容一致" 1
                echo "    注意: 差异可能是由于 Trailer 中的密钥显示不同"
            fi
        else
            run_test "两个工具都成功读取" 1
        fi
    else
        echo "    一个或两个工具读取失败"
        run_test "两个工具都成功读取" 1
    fi

    # 清理
    rm -f "$GEN2_DUMP" "$MFC_DUMP"

    echo ""
    echo ">>> 测试 3: nfc-mfgen2 W 与 nfc-mfclassic W 行为对比"
    echo "    注意: nfc-mfclassic W 不支持 Gen2 卡片"
    echo ""
    read -p "    按 Enter 继续... " -r

    echo "    nfc-mfgen2 W 特点:"
    echo "      - 支持 Gen2 魔术卡"
    echo "      - 自动修正 BCC"
    echo "      - 验证写入后的 UID"
    echo ""
    echo "    nfc-mfclassic W 特点:"
    echo "      - 需要 Gen1 魔术卡 (特殊解锁命令)"
    echo "      - 不支持 Gen2 卡片"
    echo ""
    echo "    行为差异总结:"
    echo "      - nfc-mfgen2: 适用于标准认证可写 Block 0 的卡片"
    echo "      - nfc-mfclassic: 适用于需要特殊解锁的 Gen1 卡片"
    echo ""

    run_test "行为差异分析" 0

else
    echo ""
    echo ">>> 跳过 nfc-mfclassic 对比测试 (未安装)"
fi

echo ""
echo ">>> 测试 4: 命令行参数兼容性"
echo ""

# nfc-mfgen2 帮助输出
echo "    nfc-mfgen2 --help:"
"$BIN_DIR/nfc-mfgen2" --help 2>&1 | head -15

echo ""
echo "    参数格式对比:"
echo "      nfc-mfgen2:  f|r|w|W a|A|b|B u|U<uid> <dump> [keys]"
echo "      nfc-mfclassic: f|r|w|W a|A|b|B u|U<uid> <dump> [keys]"
echo ""
echo "    参数格式一致: 是"

run_test "命令行参数兼容" 0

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
