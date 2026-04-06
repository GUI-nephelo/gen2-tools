/*
 * gen2-data.c - 通用块写入工具 (重构版)
 *
 * 用法: ./gen2-data <块号> <数据文件|hex字符串> [密钥A] [密钥B]
 *
 * 支持两种密钥格式:
 *   - 密钥A: 12字符hex (如 FFFFFFFFFFFF)
 *   - 密钥B: 紧跟密钥A后的12字符hex
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <nfc/nfc.h>
#include "gen2-write.h"  /* 引入共享库 */

static const nfc_modulation nmMifare = {
    .nmt = NMT_ISO14443A,
    .nbr = NBR_106,
};

/* 已知密钥列表（用于猜测） */
static const uint8_t known_keys[][6] = {
    {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF},
    {0xD3, 0xF7, 0xD3, 0xF7, 0xD3, 0xF7},
    {0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5},
    {0xB0, 0xB1, 0xB2, 0xB3, 0xB4, 0xB5},
    {0x4D, 0x3A, 0x99, 0xC3, 0x51, 0xDD},
    {0x1A, 0x98, 0x2C, 0x7E, 0x45, 0x9A},
    {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    {0xAB, 0xCD, 0xEF, 0x12, 0x34, 0x56}
};
#define NUM_KEYS (sizeof(known_keys) / 6)

/* 尝试用多个密钥认证 */
static int try_authenticate(nfc_device *pnd, int block, const uint8_t uid[4],
                            const uint8_t *preferred_key, int try_key_b) {
    uint8_t abtRx[265];
    uint8_t auth_cmd[12];

    nfc_device_set_property_bool(pnd, NP_EASY_FRAMING, true);
    auth_cmd[0] = try_key_b ? 0x61 : 0x60;
    auth_cmd[1] = block;
    memcpy(auth_cmd + 8, uid, 4);

    /* 先尝试指定的密钥 */
    if (preferred_key) {
        memcpy(auth_cmd + 2, preferred_key, 6);
        int res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), -1);
        if (res >= 0) return 1;  /* 成功 */
    }

    /* 遍历已知密钥 */
    for (size_t i = 0; i < NUM_KEYS; i++) {
        memcpy(auth_cmd + 2, known_keys[i], 6);
        int res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), -1);
        if (res >= 0) {
            printf("(使用已知密钥[%zu]: %02X%02X%02X%02X%02X%02X) ",
                   i + 1,
                   known_keys[i][0], known_keys[i][1], known_keys[i][2],
                   known_keys[i][3], known_keys[i][4], known_keys[i][5]);
            return 1;
        }
    }

    return 0;  /* 全部失败 */
}

int main(int argc, char *argv[]) {
    nfc_device *pnd;
    nfc_target nt;
    nfc_context *context;

    printf("=== MIFARE 数据写入工具 (Gen2 魔术卡) ===\n\n");

    if (argc < 3) {
        printf("用法: %s <块号> <数据文件|hex字符串> [密钥A] [密钥B]\n", argv[0]);
        printf("\n示例:\n");
        printf("  %s 4 data.bin                         # 写入块4（从文件）\n", argv[0]);
        printf("  %s 0 \"11 22 33 44 66 08 04 00\"        # 写入块0（hex字符串）\n", argv[0]);
        printf("  %s 7 data.bin 070000000000            # 写入块7，指定密钥A\n", argv[0]);
        printf("  %s 7 trailer.bin 070000000000 000000000000  # 写入trailer，指定KeyA和KeyB\n", argv[0]);
        printf("\nTrailer 修复示例:\n");
        printf("  %s 7 \"FF FF FF FF FF FF FF 07 80 69 FF FF FF FF FF FF\"  # 恢复默认trailer\n", argv[0]);
        printf("\n注意:\n");
        printf("  - 块0-2: 制造商区（仅 Gen2 魔术卡可写）\n");
        printf("  - 块3,7,11...: Sector Trailer（包含密钥，谨慎写入）\n");
        printf("  - Access Bits 推荐值: FF 07 80 69 (允许 KeyA/B 读写)\n");
        printf("  - 其他块: 数据区\n");
        return 1;
    }

    int block_num = atoi(argv[1]);
    uint8_t block_data[GEN2_BLOCK_SIZE];
    uint8_t key_a[GEN2_KEY_SIZE];
    uint8_t key_b[GEN2_KEY_SIZE];
    int has_key_a = 0, has_key_b = 0;

    /* 初始化为默认密钥 */
    memcpy(key_a, GEN2_DEFAULT_KEY, GEN2_KEY_SIZE);
    memcpy(key_b, GEN2_DEFAULT_KEY, GEN2_KEY_SIZE);

    /* 解析密钥A参数 */
    if (argc > 3) {
        if (strlen(argv[3]) >= 12) {
            for (int i = 0; i < GEN2_KEY_SIZE; i++) {
                unsigned int byte;
                sscanf(argv[3] + i*2, "%2x", &byte);
                key_a[i] = byte;
            }
            has_key_a = 1;
        } else {
            fprintf(stderr, "警告: 密钥A参数长度不足 (需要12个hex字符，实际%zu个): %s\n",
                    strlen(argv[3]), argv[3]);
            fprintf(stderr, "      将使用默认密钥 FFFFFFFFFFFF\n\n");
        }
    }

    /* 解析密钥B参数 */
    if (argc > 4) {
        if (strlen(argv[4]) >= 12) {
            for (int i = 0; i < GEN2_KEY_SIZE; i++) {
                unsigned int byte;
                sscanf(argv[4] + i*2, "%2x", &byte);
                key_b[i] = byte;
            }
            has_key_b = 1;
        } else {
            fprintf(stderr, "警告: 密钥B参数长度不足 (需要12个hex字符，实际%zu个): %s\n",
                    strlen(argv[4]), argv[4]);
            fprintf(stderr, "      将使用默认密钥 FFFFFFFFFFFF\n\n");
        }
    }

    /* 读取或解析数据 */
    FILE *fp = fopen(argv[2], "rb");
    if (fp) {
        size_t bytes_read = fread(block_data, 1, GEN2_BLOCK_SIZE, fp);
        fclose(fp);
        if (bytes_read < GEN2_BLOCK_SIZE) {
            fprintf(stderr, "数据文件太小: %zu bytes (需要 %d bytes)\n",
                    bytes_read, GEN2_BLOCK_SIZE);
            return 1;
        }
    } else {
        /* 尝试作为 hex 字符串解析 */
        char *str = strdup(argv[2]);
        if (!str) {
            fprintf(stderr, "内存分配失败\n");
            return 1;
        }
        char *token = strtok(str, " ");
        int count = 0;
        while (token && count < GEN2_BLOCK_SIZE) {
            unsigned int byte;
            if (sscanf(token, "%2x", &byte) == 1) {
                block_data[count++] = byte;
            }
            token = strtok(NULL, " ");
        }
        free(str);
        if (count < GEN2_BLOCK_SIZE) {
            fprintf(stderr, "无效的数据: %s, count: %d\n", argv[2], count);
            return 1;
        }
    }

    int sector = block_num / 4;

    printf("目标块: %d (扇区 %d)\n", block_num, sector);
    printf("数据:   ");
    gen2_print_hex(block_data, GEN2_BLOCK_SIZE);
    printf("密钥A:  %02X%02X%02X%02X%02X%02X", key_a[0], key_a[1], key_a[2], key_a[3], key_a[4], key_a[5]);
    if (!has_key_a) printf(" (默认)");
    printf("\n");
    printf("密钥B:  %02X%02X%02X%02X%02X%02X", key_b[0], key_b[1], key_b[2], key_b[3], key_b[4], key_b[5]);
    if (!has_key_b) printf(" (默认)");
    printf("\n\n");

    /* 初始化 libnfc */
    nfc_init(&context);
    if (!context) {
        fprintf(stderr, "无法初始化 libnfc\n");
        return 1;
    }

    pnd = nfc_open(context, NULL);
    if (!pnd) {
        fprintf(stderr, "无法打开 NFC 设备\n");
        nfc_exit(context);
        return 1;
    }

    printf("NFC 设备: %s\n\n", nfc_device_get_name(pnd));

    if (nfc_initiator_init(pnd) < 0) {
        fprintf(stderr, "无法初始化发起者模式\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }

    /* 选择卡片 */
    if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) <= 0) {
        fprintf(stderr, "未检测到卡片\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }

    printf("检测到卡片, UID: ");
    gen2_print_hex(nt.nti.nai.abtUid, nt.nti.nai.szUidLen);
    printf("\n");

    /* === 认证阶段 === */
    printf("=== 开始写入 ===\n");
    printf("认证块 %d (尝试 KeyA: %02X%02X%02X%02X%02X%02X)...",
           block_num, key_a[0], key_a[1], key_a[2], key_a[3], key_a[4], key_a[5]);
    fflush(stdout);

    int auth_ok = try_authenticate(pnd, block_num, nt.nti.nai.abtUid,
                                    has_key_a ? key_a : NULL, 0);

    if (!auth_ok) {
        printf("失败\n");
        printf("认证块 %d (尝试 KeyB: %02X%02X%02X%02X%02X%02X)...",
               block_num, key_b[0], key_b[1], key_b[2], key_b[3], key_b[4], key_b[5]);
        fflush(stdout);
        auth_ok = try_authenticate(pnd, block_num, nt.nti.nai.abtUid,
                                    has_key_b ? key_b : NULL, 1);
    }

    if (!auth_ok) {
        printf("失败\n");
        fprintf(stderr, "\n认证失败: 无法用任何已知密钥认证块 %d\n", block_num);
        fprintf(stderr, "可能原因:\n");
        fprintf(stderr, "  1. 密钥不正确\n");
        fprintf(stderr, "  2. Access Bits 损坏导致扇区锁定\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }
    printf("成功\n");

    /* === 写入阶段 === */
    printf("写入数据...");
    fflush(stdout);

    gen2_result_t res = gen2_write_block(pnd, block_num, block_data);

    if (res != GEN2_OK) {
        printf("失败\n");
        fprintf(stderr, "\n写入失败: %s\n可能原因:\n", gen2_strerror(res));
        fprintf(stderr, "  1. 该块是只读的（非魔术卡的 block 0-2）\n");
        fprintf(stderr, "  2. 卡片访问控制位不允许写入\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }
    printf("成功\n");

    /* 验证写入 */
    printf("\n=== 验证写入 ===\n");

    /* 重新选择卡片 */
    nfc_initiator_deselect_target(pnd);
    usleep(200000);
    if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) <= 0) {
        printf("警告: 无法重新选择卡片进行验证\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 0;  /* 写入已成功，只是验证失败 */
    }

    printf("重新认证 (KeyA: %02X%02X%02X%02X%02X%02X)...",
           key_a[0], key_a[1], key_a[2], key_a[3], key_a[4], key_a[5]);
    fflush(stdout);

    /* 尝试读取验证 */
    auth_ok = try_authenticate(pnd, block_num, nt.nti.nai.abtUid,
                                has_key_a ? key_a : NULL, 0);
    if (!auth_ok) {
        printf("失败\n");
        printf("尝试 KeyB: %02X%02X%02X%02X%02X%02X)...",
               key_b[0], key_b[1], key_b[2], key_b[3], key_b[4], key_b[5]);
        fflush(stdout);
        auth_ok = try_authenticate(pnd, block_num, nt.nti.nai.abtUid,
                                    has_key_b ? key_b : NULL, 1);
    }

    if (!auth_ok) {
        printf("失败\n");
        printf("警告: 写入成功但无法重新认证验证\n");
        printf("这可能是因为 trailer 的 Access Bits 或密钥被修改\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 0;
    }
    printf("成功\n");

    uint8_t read_data[GEN2_BLOCK_SIZE];
    res = gen2_read_block(pnd, block_num, read_data);

    if (res == GEN2_OK) {
        printf("块 %d 当前内容: ", block_num);
        gen2_print_hex(read_data, GEN2_BLOCK_SIZE);

        if (memcmp(read_data, block_data, GEN2_BLOCK_SIZE) == 0) {
            printf("\n验证成功: 数据匹配!\n");
        } else {
            printf("\n警告: 数据不匹配!\n");
            printf("  写入数据: ");
            gen2_print_hex(block_data, GEN2_BLOCK_SIZE);
            printf("  读出数据: ");
            gen2_print_hex(read_data, GEN2_BLOCK_SIZE);
        }
    } else {
        printf("读取验证失败: %s\n", gen2_strerror(res));
    }

    nfc_close(pnd);
    nfc_exit(context);

    return 0;
}
