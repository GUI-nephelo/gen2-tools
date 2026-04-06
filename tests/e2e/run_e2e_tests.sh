#!/bin/bash
# run_e2e_tests.sh - 运行所有 E2E 测试
#
# 用法: ./run_e2e_tests.sh [--skip-compare]
#
# 选项:
#   --skip-compare  跳过与 nfc-mfclassic 的对比测试
#
# 注意: 需要连接 NFC 硬件和放置 MIFARE Classic 卡片

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"

SKIP_COMPARE=0

# 解析参数
while [[ $# -gt 0 ]]; do
    case "$1" in
        --skip-compare)
            SKIP_COMPARE=1
            shift
            ;;
        *)
            echo "未知参数: $1"
            exit 1
            ;;
    esac
done

echo "========================================="
echo "   gen2-tools E2E 测试套件"
echo "========================================="
echo ""
echo "项目根目录: $PROJECT_ROOT"
echo ""

# 检查工具
if [ ! -x "$PROJECT_ROOT/bin/nfc-mfgen2" ]; then
    echo ">>> 编译项目..."
    cd "$PROJECT_ROOT"
    make clean && make
    if [ $? -ne 0 ]; then
        echo "错误: 编译失败"
        exit 1
    fi
    cd - > /dev/null
fi

# 生成测试数据
echo ">>> 生成测试 fixtures..."
"$SCRIPT_DIR/../fixtures/generate_fixtures.sh"
if [ $? -ne 0 ]; then
    echo "警告: 生成 fixtures 失败"
fi
echo ""

# 测试计数
TOTAL_TESTS=0
PASSED_TESTS=0
FAILED_TESTS=0

run_e2e_test() {
    local script="$1"
    local name="$2"

    TOTAL_TESTS=$((TOTAL_TESTS + 1))
    echo ""
    echo "========================================="
    echo "  运行: $name"
    echo "========================================="

    "$script"
    local result=$?

    if [ $result -eq 0 ]; then
        PASSED_TESTS=$((PASSED_TESTS + 1))
    else
        FAILED_TESTS=$((FAILED_TESTS + 1))
    fi
}

# 运行各项测试
run_e2e_test "$SCRIPT_DIR/test_read_card.sh" "读取卡片测试"
run_e2e_test "$SCRIPT_DIR/test_write_card.sh" "写入卡片测试"
run_e2e_test "$SCRIPT_DIR/test_format.sh" "格式化卡片测试"
run_e2e_test "$SCRIPT_DIR/test_uid_change.sh" "UID 修改测试"

if [ $SKIP_COMPARE -eq 0 ]; then
    run_e2e_test "$SCRIPT_DIR/test_compare_tools.sh" "工具对比测试"
else
    echo ""
    echo ">>> 跳过工具对比测试"
fi

# 汇总
echo ""
echo "========================================="
echo "   E2E 测试汇总"
echo "========================================="
echo "  总计: $TOTAL_TESTS"
echo "  通过: $PASSED_TESTS"
echo "  失败: $FAILED_TESTS"
echo "========================================="

if [ $FAILED_TESTS -eq 0 ]; then
    echo ""
    echo "所有 E2E 测试通过!"
    exit 0
else
    echo ""
    echo "部分测试失败，请检查日志"
    exit 1
fi
