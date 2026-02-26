/*
 * gen2-write.c - Gen2 魔术卡写入工具
 *
 * 用法:
 *   gen2-write w <dump.mfd> [keys.mfd]  - 写入数据区（跳过 block 0-2）
 *   gen2-write W <dump.mfd> [keys.mfd]  - 写入全部（包括 UID/Block 0）
 *   gen2-write r <dump.mfd>             - 读取卡片到文件
 *
 * Gen2 魔术卡特点:
 *   - 无需特殊解锁命令
 *   - 通过标准认证即可写入 block 0
 *   - 完全兼容普通 M1 卡命令
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <nfc/nfc.h>

#define BLOCK_SIZE 16
#define SECTOR_COUNT 16
#define BLOCK_COUNT 64

// 默认密钥
static const uint8_t default_key[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

// MIFARE 访问控制位结构
typedef struct {
    uint8_t key_a[6];
    uint8_t access_bits[4];
    uint8_t key_b[6];
} sector_trailer;

static nfc_device *pnd = NULL;
static nfc_target nt;
static const nfc_modulation nmMifare = {
    .nmt = NMT_ISO14443A,
    .nbr = NBR_106,
};

// 存储密钥
static uint8_t sector_keys[SECTOR_COUNT][6];

static void print_hex(const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        printf("%02x ", data[i]);
    }
    printf("\n");
}

static void print_usage(const char *prog) {
    printf("Gen2 魔术卡写入工具\n\n");
    printf("用法:\n");
    printf("  %s r <dump.mfd>                    - 读取卡片到文件\n", prog);
    printf("  %s w <dump.mfd> [keys.mfd]         - 写入数据区（跳过 block 0-2）\n", prog);
    printf("  %s W <dump.mfd> [keys.mfd]         - 写入全部（包括 UID/block 0）\n", prog);
    printf("  %s f                               - 格式化卡片（清空数据）\n", prog);
    printf("\n说明:\n");
    printf("  w - 只写入数据区，保护制造商块（block 0-2）\n");
    printf("  W - 写入整个卡片，包括 UID（需要 Gen2 魔术卡）\n");
    printf("  keys.mfd - 可选，包含扇区密钥的转储文件\n");
    printf("\n示例:\n");
    printf("  %s r card.mfd                      # 读取卡片\n", prog);
    printf("  %s w card.mfd                      # 写入数据区\n", prog);
    printf("  %s W new_card.mfd                  # 写入完整卡片（修改UID）\n", prog);
}

// 初始化密钥为默认值
static void init_keys(void) {
    for (int i = 0; i < SECTOR_COUNT; i++) {
        memcpy(sector_keys[i], default_key, 6);
    }
}

// 从 dump 文件加载密钥
static int load_keys(const char *filename) {
    FILE *fp = fopen(filename, "rb");
    if (!fp) return -1;

    uint8_t block[BLOCK_SIZE];
    for (int sector = 0; sector < SECTOR_COUNT; sector++) {
        int trailer_block = sector * 4 + 3;
        fseek(fp, trailer_block * BLOCK_SIZE, SEEK_SET);
        if (fread(block, 1, BLOCK_SIZE, fp) == BLOCK_SIZE) {
            memcpy(sector_keys[sector], block, 6);  // Key A
        }
    }

    fclose(fp);
    return 0;
}

// 认证扇区
static int authenticate(int block_num, const uint8_t *key, int use_key_b) {
    uint8_t abtRx[265];
    uint8_t auth_cmd[12];

    auth_cmd[0] = use_key_b ? 0x61 : 0x60;  // 0x60=Auth A, 0x61=Auth B
    auth_cmd[1] = block_num;
    memcpy(auth_cmd + 2, key, 6);
    memcpy(auth_cmd + 8, nt.nti.nai.abtUid, 4);

    int res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), 0);
    return res >= 0 ? 0 : -1;
}

// 读取单个块
static int read_block(int block_num, uint8_t *data) {
    uint8_t abtRx[265];
    uint8_t read_cmd[] = { 0x30, block_num };

    int res = nfc_initiator_transceive_bytes(pnd, read_cmd, 2, abtRx, sizeof(abtRx), 0);
    if (res >= BLOCK_SIZE) {
        memcpy(data, abtRx, BLOCK_SIZE);
        return 0;
    }
    return -1;
}

// 写入单个块
static int write_block(int block_num, const uint8_t *data) {
    uint8_t abtRx[265];
    uint8_t write_cmd[BLOCK_SIZE + 2];

    write_cmd[0] = 0xA0;
    write_cmd[1] = block_num;
    memcpy(write_cmd + 2, data, BLOCK_SIZE);

    int res = nfc_initiator_transceive_bytes(pnd, write_cmd, BLOCK_SIZE + 2, abtRx, sizeof(abtRx), 0);
    return res >= 0 ? 0 : -1;
}

// 获取块所在的扇区
static int get_sector(int block_num) {
    if (block_num < 128) {
        return block_num / 4;
    } else {
        return 32 + (block_num - 128) / 16;
    }
}

// 检查是否是 Sector Trailer
static int is_sector_trailer(int block_num) {
    if (block_num < 128) {
        return (block_num % 4) == 3;
    } else {
        return ((block_num - 128) % 16) == 15;
    }
}

// 读取卡片
static int read_card(const char *filename) {
    printf("读取卡片...\n");

    uint8_t dump[BLOCK_COUNT * BLOCK_SIZE];
    int success_count = 0;

    for (int block = 0; block < BLOCK_COUNT; block++) {
        int sector = get_sector(block);

        // 重新选择卡片
        if (block > 0 && (block % 4 == 0)) {
            nfc_initiator_deselect_target(pnd);
            usleep(50000);
            if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) <= 0) {
                printf("x");
                fflush(stdout);
                continue;
            }
        }

        // 认证
        if (authenticate(block, sector_keys[sector], 0) < 0) {
            // 尝试 Key B
            if (authenticate(block, sector_keys[sector], 1) < 0) {
                printf("x");
                fflush(stdout);
                memset(dump + block * BLOCK_SIZE, 0, BLOCK_SIZE);
                continue;
            }
        }

        // 读取
        if (read_block(block, dump + block * BLOCK_SIZE) == 0) {
            printf(".");
            success_count++;
        } else {
            printf("x");
            memset(dump + block * BLOCK_SIZE, 0, BLOCK_SIZE);
        }
        fflush(stdout);
    }

    printf("\n读取完成: %d/%d 块\n", success_count, BLOCK_COUNT);

    // 写入文件
    FILE *fp = fopen(filename, "wb");
    if (!fp) {
        fprintf(stderr, "无法创建文件: %s\n", filename);
        return -1;
    }
    fwrite(dump, 1, sizeof(dump), fp);
    fclose(fp);

    printf("已保存到: %s\n", filename);
    return 0;
}

// 写入卡片
static int write_card(const char *filename, int write_uid) {
    printf("读取转储文件: %s\n", filename);

    FILE *fp = fopen(filename, "rb");
    if (!fp) {
        fprintf(stderr, "无法打开文件: %s\n", filename);
        return -1;
    }

    uint8_t dump[BLOCK_COUNT * BLOCK_SIZE];
    size_t bytes = fread(dump, 1, sizeof(dump), fp);
    fclose(fp);

    if (bytes < BLOCK_COUNT * BLOCK_SIZE) {
        printf("警告: 文件只有 %zu 字节\n", bytes);
    }

    printf("\n写入模式: %s\n", write_uid ? "完整写入（含UID）" : "数据写入（保护UID）");
    printf("开始写入...\n");

    int success_count = 0;
    int skip_count = 0;

    for (int block = 0; block < BLOCK_COUNT; block++) {
        // 判断是否跳过
        int skip = 0;
        if (!write_uid && block <= 2) {
            // 不写 UID 模式下，跳过 block 0-2
            skip = 1;
        }

        if (skip) {
            printf("s");  // s = skipped
            skip_count++;
            fflush(stdout);
            continue;
        }

        int sector = get_sector(block);

        // 重新选择卡片（每扇区开始时）
        if (block > 0 && (block % 4 == 0)) {
            nfc_initiator_deselect_target(pnd);
            usleep(50000);
            if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) <= 0) {
                printf("x");
                fflush(stdout);
                continue;
            }
        }

        // 认证
        if (authenticate(block, sector_keys[sector], 0) < 0) {
            if (authenticate(block, sector_keys[sector], 1) < 0) {
                printf("x");
                fflush(stdout);
                continue;
            }
        }

        // 写入
        if (write_block(block, dump + block * BLOCK_SIZE) == 0) {
            printf(".");
            success_count++;
        } else {
            printf("x");
        }
        fflush(stdout);
    }

    printf("\n写入完成: %d 成功, %d 跳过, %d 失败\n",
           success_count, skip_count, BLOCK_COUNT - success_count - skip_count);

    // 验证 UID（如果修改了）
    if (write_uid) {
        printf("\n验证新 UID...\n");
        nfc_initiator_deselect_target(pnd);
        usleep(100000);
        if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) > 0) {
            printf("新 UID: ");
            print_hex(nt.nti.nai.abtUid, nt.nti.nai.szUidLen);

            // 对比 dump 中的 UID
            if (memcmp(nt.nti.nai.abtUid, dump, 4) == 0) {
                printf("✓ UID 验证成功!\n");
            } else {
                printf("✗ UID 不匹配!\n");
            }
        }
    }

    return 0;
}

// 格式化卡片
static int format_card(void) {
    printf("格式化卡片...\n");

    // 空数据块
    uint8_t empty_block[BLOCK_SIZE] = {0};

    // 默认 Sector Trailer: KeyA=FFFFFFFFFFFF, Access=FF078069, KeyB=FFFFFFFFFFFF
    uint8_t default_trailer[BLOCK_SIZE] = {
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,  // Key A
        0xFF, 0x07, 0x80, 0x69,              // Access Bits
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF   // Key B
    };

    int success = 0;

    for (int block = 0; block < BLOCK_COUNT; block++) {
        int sector = get_sector(block);

        // 重新选择
        if (block > 0 && (block % 4 == 0)) {
            nfc_initiator_deselect_target(pnd);
            usleep(50000);
            if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) <= 0) {
                printf("x");
                fflush(stdout);
                continue;
            }
        }

        // 认证
        if (authenticate(block, sector_keys[sector], 0) < 0) {
            if (authenticate(block, sector_keys[sector], 1) < 0) {
                printf("x");
                fflush(stdout);
                continue;
            }
        }

        // 写入
        const uint8_t *data = is_sector_trailer(block) ? default_trailer : empty_block;
        if (write_block(block, data) == 0) {
            printf(".");
            success++;
        } else {
            printf("x");
        }
        fflush(stdout);
    }

    printf("\n格式化完成: %d/%d 块\n", success, BLOCK_COUNT);
    return 0;
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        print_usage(argv[0]);
        return 1;
    }

    char mode = argv[1][0];
    const char *dump_file = NULL;
    const char *keys_file = NULL;

    if (mode == 'r' || mode == 'w' || mode == 'W') {
        if (argc < 3) {
            fprintf(stderr, "错误: 需要指定转储文件\n");
            print_usage(argv[0]);
            return 1;
        }
        dump_file = argv[2];
        keys_file = (argc > 3) ? argv[3] : NULL;
    }

    // 初始化密钥
    init_keys();
    if (keys_file) {
        printf("加载密钥文件: %s\n", keys_file);
        load_keys(keys_file);
    }

    // 初始化 libnfc
    nfc_context *context;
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

    printf("NFC 设备: %s\n", nfc_device_get_name(pnd));

    if (nfc_initiator_init(pnd) < 0) {
        fprintf(stderr, "无法初始化发起者模式\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }

    // 选择卡片
    if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) <= 0) {
        fprintf(stderr, "未检测到卡片\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }

    printf("检测到卡片: ");
    print_hex(nt.nti.nai.abtUid, nt.nti.nai.szUidLen);
    printf("ATQA: %02X %02X, SAK: %02X\n\n",
           nt.nti.nai.abtAtqa[0], nt.nti.nai.abtAtqa[1], nt.nti.nai.btSak);

    // 执行操作
    int result = 0;
    switch (mode) {
        case 'r':
            result = read_card(dump_file);
            break;
        case 'w':
            result = write_card(dump_file, 0);  // 不写 UID
            break;
        case 'W':
            result = write_card(dump_file, 1);  // 写入 UID
            break;
        case 'f':
            result = format_card();
            break;
        default:
            fprintf(stderr, "未知模式: %c\n", mode);
            print_usage(argv[0]);
            result = 1;
    }

    nfc_close(pnd);
    nfc_exit(context);

    return result;
}
