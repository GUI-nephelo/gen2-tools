#!/bin/bash
# generate_fixtures.sh - 生成测试数据文件
#
# 用法: ./generate_fixtures.sh
# 生成用于单元测试和集成测试的固定测试数据

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "=== 生成测试 fixtures ==="

# block0_valid.bin - 有效的 Block 0 数据
# UID: 11 22 33 44, BCC: 11^22^33^44 = 44
echo -ne '\x11\x22\x33\x44\x44\x08\x04\x00\x62\x63\x64\x65\x66\x67\x68\x69' > "$SCRIPT_DIR/block0_valid.bin"
echo "生成: block0_valid.bin (有效 Block 0, UID=11223344, BCC=44)"

# block0_invalid_bcc.bin - BCC 错误的 Block 0 数据
# UID: 11 22 33 44, BCC: FF (错误)
echo -ne '\x11\x22\x33\x44\xFF\x08\x04\x00\x62\x63\x64\x65\x66\x67\x68\x69' > "$SCRIPT_DIR/block0_invalid_bcc.bin"
echo "生成: block0_invalid_bcc.bin (BCC 错误, UID=11223344, BCC=FF)"

# data_16_zero.bin - 16 字节全 0
echo -ne '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00' > "$SCRIPT_DIR/data_16_zero.bin"
echo "生成: data_16_zero.bin (16 字节全 0)"

# data_16_ff.bin - 16 字节全 FF
echo -ne '\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF' > "$SCRIPT_DIR/data_16_ff.bin"
echo "生成: data_16_ff.bin (16 字节全 FF)"

# sector_trailer.bin - 标准 Sector Trailer
# KeyA: FFFFFFFFFFFF, Access: FF078069, KeyB: FFFFFFFFFFFF
echo -ne '\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x07\x80\x69\xFF\xFF\xFF\xFF\xFF\xFF' > "$SCRIPT_DIR/sector_trailer.bin"
echo "生成: sector_trailer.bin (标准 Sector Trailer)"

# test_card_1k.bin - 模拟完整 1K 卡片数据 (1024 字节)
# Block 0: 有效 UID
# Block 1-2: 填充
# Block 3: Sector 0 Trailer
# Block 4-63: 数据块
{
    # Block 0 - 有效 Block 0
    printf '\x11\x22\x33\x44\x44\x08\x04\x00\x62\x63\x64\x65\x66\x67\x68\x69'

    # Block 1-2 - 填充数据
    for i in {1..2}; do
        printf '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00'
    done

    # Block 3 - Sector 0 Trailer
    printf '\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x07\x80\x69\xFF\xFF\xFF\xFF\xFF\xFF'

    # Block 4-62 - 数据块 (填充块号)
    for block in {4..62}; do
        printf "\\x$(printf '%02x' $block)"
        printf '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00'
    done

    # Block 63 - Sector 15 Trailer
    printf '\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x07\x80\x69\xFF\xFF\xFF\xFF\xFF\xFF'
} > "$SCRIPT_DIR/test_card_1k.bin"
echo "生成: test_card_1k.bin (完整 1K 卡片数据, 1024 字节)"

# keys_file.bin - 模拟密钥文件 (用于读取测试)
# 包含所有 16 个扇区的 Trailer
{
    for sector in {0..15}; do
        # KeyA: FFFFFFFFFFFF
        printf '\xFF\xFF\xFF\xFF\xFF\xFF'
        # Access Bits: FF078069
        printf '\xFF\x07\x80\x69'
        # KeyB: FFFFFFFFFFFF
        printf '\xFF\xFF\xFF\xFF\xFF\xFF'
    done
} > "$SCRIPT_DIR/keys_file.bin"
echo "生成: keys_file.bin (密钥文件, 256 字节)"

# block0_uid_aa.bin - 另一个有效 UID (AA BB CC DD)
# BCC: AA ^ BB ^ CC ^ DD = 00
echo -ne '\xAA\xBB\xCC\xDD\x00\x08\x04\x00\x62\x63\x64\x65\x66\x67\x68\x69' > "$SCRIPT_DIR/block0_uid_aa.bin"
echo "生成: block0_uid_aa.bin (有效 Block 0, UID=AABBCCDD, BCC=00)"

echo ""
echo "=== 验证生成的文件 ==="
ls -la "$SCRIPT_DIR"/*.bin

echo ""
echo "=== 完成 ==="
