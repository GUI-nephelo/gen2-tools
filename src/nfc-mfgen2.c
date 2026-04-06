/*
 * nfc-mfgen2.c - Gen2 MIFARE 魔术卡读写工具 (重构版)
 *
 * 用法 (对齐 nfc-mfclassic):
 *   nfc-mfgen2 r|w|W|f a|b|A|B u|U<uid> <dump.mfd> [keys.mfd]
 *
 * 模式:
 *   r - 读取卡片
 *   w - 写入数据区（跳过 block 0-2，保护 UID）
 *   W - 写入全部（包括 block 0，修改 UID）
 *   f - 格式化卡片
 *
 * Gen2 卡特点: 通过标准认证即可写入 block 0
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <getopt.h>
#include <nfc/nfc.h>
#include "gen2-write.h"  /* 引入共享库 */

static const nfc_modulation nmMifare = {
    .nmt = NMT_ISO14443A,
    .nbr = NBR_106,
};

static nfc_device *pnd = NULL;
static nfc_target nt;
static int use_key_b = 0;  /* 0 = KeyA, 1 = KeyB */
static int allow_dangerous_access = 0;  /* --dangerous-access-bit flag */
static int ignore_errors = 0;  /* --ignore flag */
static int verbose = 0;  /* -v/--verbose flag */

/* 最大错误数量 */
#define MAX_ERRORS GEN2_BLOCK_COUNT

/* 错误记录结构 */
typedef struct {
    int block;
    gen2_result_t result;
    int sector;
    int is_trailer;
    int is_auth_error;
} write_error_t;

/* 错误列表（替代单个 last_error） */
static write_error_t error_list[MAX_ERRORS];
static int error_count = 0;

/* 已知密钥列表（用于猜测）- nfc-mfgen2 特有功能 */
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

/* 每个扇区的 KeyA 和 KeyB（独立存储）*/
static uint8_t sector_key_a[GEN2_SECTOR_COUNT][GEN2_KEY_SIZE];
static uint8_t sector_key_b[GEN2_SECTOR_COUNT][GEN2_KEY_SIZE];

static uint8_t dump_data[GEN2_BLOCK_COUNT * GEN2_BLOCK_SIZE];
static int has_key_file = 0;  /* 是否有密钥文件 */

static void print_usage(const char *prog) {
    printf("Usage: %s [OPTIONS] f|r|w|W a|b u|U<01ab23cd> <dump.mfd> [<keys_in.mfd> [<keys_out.mfd>]]\n", prog);
    printf("\n");
    printf("  f|r|w|W     - Format (f) or Read (r) or Write data (w) or Write all (W)\n");
    printf("                w = write data blocks only (protect block 0-2)\n");
    printf("                W = write all blocks including block 0 (Gen2 card required)\n");
    printf("  a|b         - Use A or B keys for authentication\n");
    printf("  u|U<uid>    - Use any uid (u) or specific uid (U01ab23cd)\n");
    printf("  <dump.mfd>  - MiFare Dump file\n");
    printf("  [<keys_in.mfd>]  - Optional input key file (for authentication)\n");
    printf("  [<keys_out.mfd>] - Optional output key file (save keys after write)\n");
    printf("\n");
    printf("OPTIONS:\n");
    printf("  -I, --ignore              Ignore errors and continue operation\n");
    printf("  -v, --verbose             Show detailed output (error summary)\n");
    printf("  -h, --help                Show this help message\n");
    printf("      --dangerous-access-bit  Allow writing dangerous access bits (sector lockout risk)\n");
    printf("\n");
    printf("Note: W mode auto-fixes BCC (Block 0 byte 4) to match UID checksum.\n");
    printf("Note: w/W mode saves keys to keys_out.mfd if specified.\n");
    printf("\n");
    printf("Examples:\n");
    printf("  %s r a u card.mfd                      # Read card\n", prog);
    printf("  %s w a u card.mfd                      # Write data (protect UID)\n", prog);
    printf("  %s W a u newcard.mfd                   # Write all (change UID)\n", prog);
    printf("  %s w a u card.mfd keys.mfd             # Write with input keys\n", prog);
    printf("  %s w a u card.mfd keys.mfd newkeys.mfd # Write and save new keys\n", prog);
    printf("  %s f a u dummy.mfd                     # Format card\n", prog);
    printf("  %s -I r a u card.mfd                   # Read, ignore errors\n", prog);
    printf("  %s -v r a u card.mfd                   # Read with verbose output\n", prog);
    printf("  %s -Iv w a u card.mfd                  # Write, ignore errors, verbose\n", prog);
    printf("  %s --dangerous-access-bit w a u card.mfd  # Allow dangerous access bits\n", prog);
}

/* 添加错误到列表 */
static int add_error(int block, gen2_result_t result, int is_auth_error) {
    if (error_count >= MAX_ERRORS) return -1;
    write_error_t *err = &error_list[error_count];
    err->block = block;
    err->result = result;
    err->sector = gen2_get_sector(block);
    err->is_trailer = gen2_is_trailer(block);
    err->is_auth_error = is_auth_error;
    error_count++;
    return 0;
}

/* 清空错误列表 */
static void clear_errors(void) {
    error_count = 0;
}

/* 打印错误汇总 */
static void print_error_summary(void) {
    if (error_count == 0) return;
    if (!verbose) return;  /* 只有 verbose 模式才打印 */

    printf("\n");
    printf("========================================\n");
    printf("ERROR SUMMARY: %d error(s)\n", error_count);
    printf("========================================\n");

    for (int i = 0; i < error_count; i++) {
        write_error_t *err = &error_list[i];
        printf("  Block %2d-%2d: %s\n",
               err->block,
               err->sector,
               gen2_strerror(err->result));
    }

    printf("========================================\n");
}

static void init_keys(void) {
    /* 初始化为 0x00（与 nfc-mfclassic 行为一致）*/
    memset(sector_key_a, 0, sizeof(sector_key_a));
    memset(sector_key_b, 0, sizeof(sector_key_b));
}

static int load_keys(const char *filename) {
    FILE *fp = fopen(filename, "rb");
    if (!fp) return -1;

    uint8_t block[GEN2_BLOCK_SIZE];
    for (int sector = 0; sector < GEN2_SECTOR_COUNT; sector++) {
        int trailer = sector * 4 + 3;
        fseek(fp, trailer * GEN2_BLOCK_SIZE, SEEK_SET);
        if (fread(block, 1, GEN2_BLOCK_SIZE, fp) == GEN2_BLOCK_SIZE) {
            /* Trailer 结构: KeyA[6] + AccessBits[4] + KeyB[6] */
            memcpy(sector_key_a[sector], block, 6);      /* KeyA */
            memcpy(sector_key_b[sector], block + 10, 6); /* KeyB */
#ifdef DEBUG
            printf("Sector %2d Key_A:%02X%02X%02X%02X%02X%02X Key_B:%02X%02X%02X%02X%02X%02X \n", sector,
                block[0],block[1],block[2],block[3],block[4],block[5],
                block[10],block[11],block[12],block[13],block[14],block[15]
            );
#endif

        }
    }
    fclose(fp);
    return 0;
}

/* 保存密钥到文件 */
static int save_keys(const char *filename) {
    FILE *fp = fopen(filename, "wb");
    if (!fp) {
        fprintf(stderr, "Cannot create key file: %s\n", filename);
        return -1;
    }

    /* 写入 1024 字节（64 块 × 16 字节） */
    uint8_t block[GEN2_BLOCK_SIZE];
    for (int b = 0; b < GEN2_BLOCK_COUNT; b++) {
        if (gen2_is_trailer(b)) {
            int sector = gen2_get_sector(b);
            /* Trailer 结构: KeyA[6] + AccessBits[4] + KeyB[6] */
            memcpy(block, sector_key_a[sector], 6);
            block[6] = 0xFF;  /* Access Bits 默认值 */
            block[7] = 0x07;
            block[8] = 0x80;
            block[9] = 0x69;
            memcpy(block + 10, sector_key_b[sector], 6);
        } else {
            /* 非 Trailer 块填充 0x00 */
            memset(block, 0, GEN2_BLOCK_SIZE);
        }
        fwrite(block, 1, GEN2_BLOCK_SIZE, fp);
    }
    fclose(fp);
    printf("Keys saved to: %s\n", filename);
    return 0;
}

/*
 * 认证函数 - 包含密钥猜测逻辑（nfc-mfgen2 特有功能）
 * 保留此函数因为共享库不支持密钥猜测
 */
static int authenticate(int block, int try_key_b) {
    uint8_t abtRx[265];
    uint8_t auth_cmd[12];

    /* 设置 EASY_FRAMING (ACR122U 需要) */
    nfc_device_set_property_bool(pnd, NP_EASY_FRAMING, true);

    int sector = gen2_get_sector(block);
    auth_cmd[0] = try_key_b ? 0x61 : 0x60;
    auth_cmd[1] = block;
    memcpy(auth_cmd + 8, nt.nti.nai.abtUid, 4);

    /* 如果有密钥文件，先尝试已加载的密钥 */
    if (has_key_file) {
        if (try_key_b) {
            memcpy(auth_cmd + 2, sector_key_b[sector], 6);
        } else {
            memcpy(auth_cmd + 2, sector_key_a[sector], 6);
        }

        int res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), -1);
        if (res >= 0) {
            return 0;  /* 密钥文件中的密钥成功 */
        }
    }

    /* 遍历所有已知密钥进行猜测 */
    for (size_t i = 0; i < NUM_KEYS; i++) {
        memcpy(auth_cmd + 2, known_keys[i], 6);
        int res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), -1);
        if (res >= 0) {
            /* 猜测成功，存储密钥 */
            if (try_key_b) {
                memcpy(sector_key_b[sector], known_keys[i], 6);
            } else {
                memcpy(sector_key_a[sector], known_keys[i], 6);
            }
            return 0;
        }
    }

    return -1;
}

/* reconnect 函数保留用于未来扩展 */
/*
static int reconnect(void) {
    nfc_initiator_deselect_target(pnd);
    usleep(50000);
    if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) <= 0) {
        return -1;
    }
    return 0;
}
*/

static int read_card(const char *filename) {
    int ok = 0, fail = 0;
    int last_failure = 0;

    clear_errors();  /* 清空错误列表 */

    printf("Reading out %d blocks |", GEN2_BLOCK_COUNT);
    fflush(stdout);

    for (int b = 0; b < GEN2_BLOCK_COUNT; b++) {
        /* 只在新扇区的第一个块时，如果之前有失败，才重新选择 */
        if (gen2_is_first_block(b) && last_failure) {
            if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) <= 0) {
                printf("x"); fail++;
                add_error(b, GEN2_ERR_AUTH, 1);
                memset(dump_data + b * GEN2_BLOCK_SIZE, 0, GEN2_BLOCK_SIZE);
                fflush(stdout);
                if (!ignore_errors) {
                    print_error_summary();
                    return -1;
                }
                continue;
            }
            last_failure = 0;
        }

        /* 每个扇区的第一个块需要认证 */
        if (gen2_is_first_block(b)) {
            if (authenticate(b, use_key_b) < 0) {
                printf("x"); fail++;
                last_failure = 1;
                add_error(b, GEN2_ERR_AUTH, 1);
                memset(dump_data + b * GEN2_BLOCK_SIZE, 0, GEN2_BLOCK_SIZE);
                fflush(stdout);
                if (!ignore_errors) {
                    print_error_summary();
                    return -1;
                }
                continue;
            }
        }

        /* 使用共享库函数读取块 */
        gen2_result_t res = gen2_read_block(pnd, b, dump_data + b * GEN2_BLOCK_SIZE);

        if (res == GEN2_OK) {
            /* 对于 trailer 块，KeyA 和 KeyB 不可读（返回0）*/
            /* 用猜测/加载的密钥替换 */
            if (gen2_is_trailer(b)) {
                int sector = gen2_get_sector(b);
                /* KeyA 从 sector_key_a 复制 */
                memcpy(dump_data + b * GEN2_BLOCK_SIZE, sector_key_a[sector], 6);
                /* AccessBits (bytes 6-9) 保持卡片返回值 */
                /* KeyB 从 sector_key_b 复制 */
                memcpy(dump_data + b * GEN2_BLOCK_SIZE + 10, sector_key_b[sector], 6);
            }
            printf("."); ok++;
            last_failure = 0;
        } else {
            printf("x"); fail++;
            last_failure = 1;
            add_error(b, res, 0);
            memset(dump_data + b * GEN2_BLOCK_SIZE, 0, GEN2_BLOCK_SIZE);
            fflush(stdout);
            if (!ignore_errors) {
                print_error_summary();
                return -1;
            }
        }
        fflush(stdout);
    }

    printf("|\nDone, %d of %d blocks read.\n", ok, GEN2_BLOCK_COUNT);

    /* 如果有错误，打印汇总 */
    if (fail > 0) {
        print_error_summary();
    }

    FILE *fp = fopen(filename, "wb");
    if (!fp) {
        fprintf(stderr, "Cannot create %s\n", filename);
        return -1;
    }
    fwrite(dump_data, 1, sizeof(dump_data), fp);
    fclose(fp);
    printf("Writing data to file: %s ...Done.\n", filename);

    return (fail > 0 && !ignore_errors) ? -1 : 0;
}

static int write_card(const char *filename, int write_uid, const char *keys_out) {
    FILE *fp = fopen(filename, "rb");
    if (!fp) {
        fprintf(stderr, "Cannot open %s\n", filename);
        return -1;
    }

    size_t bytes = fread(dump_data, 1, sizeof(dump_data), fp);
    fclose(fp);

    if (bytes < sizeof(dump_data)) {
        printf("Warning: file has only %zu bytes\n", bytes);
    }

    /* W 模式: 自动修正 Block 0 的 BCC 校验字节 */
    if (write_uid) {
        uint8_t calc_bcc = gen2_calc_bcc(dump_data);
        uint8_t file_bcc = dump_data[4];

        if (calc_bcc != file_bcc) {
            printf("BCC fix: %02X -> %02X (UID: %02X %02X %02X %02X)\n",
                   file_bcc, calc_bcc,
                   dump_data[0], dump_data[1], dump_data[2], dump_data[3]);
            dump_data[4] = calc_bcc;
        }
    }

    int ok = 0, fail = 0, skip = 0;
    int last_failure = 0;
    int sector_authenticated[GEN2_SECTOR_COUNT] = {0};  /* 追踪每个扇区的认证状态 */

    clear_errors();  /* 清空错误列表 */

    printf("Writing %d blocks |", GEN2_BLOCK_COUNT);
    fflush(stdout);

    for (int b = 0; b < GEN2_BLOCK_COUNT; b++) {
        int sector = gen2_get_sector(b);

        /* w 模式跳过 block 0-2 */
        if (!write_uid && b <= 2) {
            printf("s"); skip++;
            fflush(stdout);
            continue;
        }

        /* 只在新扇区的第一个块时，如果之前有失败，才重新选择 */
        if (gen2_is_first_block(b) && last_failure) {
            if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) <= 0) {
                printf("x"); fail++;
                add_error(b, GEN2_ERR_AUTH, 1);
                fflush(stdout);
                if (!ignore_errors) {
                    print_error_summary();
                    return -1;
                }
                continue;
            }
            last_failure = 0;
        }

        /* 如果该扇区尚未认证，先进行认证 */
        if (!sector_authenticated[sector]) {
            if (authenticate(b, use_key_b) < 0) {
                printf("x"); fail++;
                last_failure = 1;
                add_error(b, GEN2_ERR_AUTH, 1);
                fflush(stdout);
                if (!ignore_errors) {
                    print_error_summary();
                    return -1;
                }
                continue;
            }
            sector_authenticated[sector] = 1;
        }

        /* 访问位验证: 在写入 Sector Trailer 前检查访问位安全性 */
        if (gen2_is_trailer(b)) {
            uint8_t *access_bits = dump_data + b * GEN2_BLOCK_SIZE + 6;
            gen2_access_level_t level = gen2_validate_access_bits(access_bits);

            if (level == GEN2_ACCESS_INVALID) {
                printf("\n\nERROR: Invalid access bits detected at block %d (sector %d)\n", b, sector);
                printf("  Access bits: %02X %02X %02X %02X\n",
                       access_bits[0], access_bits[1], access_bits[2], access_bits[3]);
                printf("  The access bit encoding is malformed and cannot be written.\n");
                printf("  Operation aborted to prevent card damage.\n");
                return -1;
            }

            if (level == GEN2_ACCESS_DANGEROUS && !allow_dangerous_access) {
                printf("\n\nWARNING: Dangerous access bits detected at block %d (sector %d)\n", b, sector);
                printf("  Access bits: %02X %02X %02X %02X\n",
                       access_bits[0], access_bits[1], access_bits[2], access_bits[3]);
                printf("  Level: %s\n", gen2_access_level_str(level));
                printf("  This configuration may permanently lock the sector!\n");
                printf("\n");
                printf("  To proceed, re-run with --dangerous-access-bit flag.\n");
                return -1;
            }

            if (level == GEN2_ACCESS_CAUTION && !allow_dangerous_access) {
                printf("\n\nCAUTION: Unusual access bits detected at block %d (sector %d)\n", b, sector);
                printf("  Access bits: %02X %02X %02X %02X\n",
                       access_bits[0], access_bits[1], access_bits[2], access_bits[3]);
                printf("  Level: %s\n", gen2_access_level_str(level));
                printf("  This configuration is unusual but recoverable.\n");
                printf("\n");
                printf("  To proceed, re-run with --dangerous-access-bit flag.\n");
                return -1;
            }
        }

        /* 使用共享库函数写入块 */
        gen2_result_t res = gen2_write_block(pnd, b, dump_data + b * GEN2_BLOCK_SIZE);

        if (res == GEN2_OK) {
            printf("."); ok++;
            last_failure = 0;
        } else {
            printf("x"); fail++;
            last_failure = 1;
            add_error(b, res, 0);
            fflush(stdout);
            if (!ignore_errors) {
                print_error_summary();
                return -1;
            }
        }
        fflush(stdout);
    }

    printf("|\nDone, %d of %d blocks written.\n", ok + skip, GEN2_BLOCK_COUNT);

    /* 如果有错误，打印汇总 */
    if (fail > 0) {
        print_error_summary();
    }

    /* W 模式验证 UID */
    if (write_uid && ok > 0) {
        usleep(100000);
        nfc_initiator_deselect_target(pnd);
        usleep(50000);
        if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) > 0) {
            printf("\nNew UID: ");
            gen2_print_hex(nt.nti.nai.abtUid, nt.nti.nai.szUidLen);
            if (memcmp(nt.nti.nai.abtUid, dump_data, 4) == 0) {
                printf("UID verified OK!\n");
            }
        }
    }

    /* 保存密钥到 key 文件 */
    if (keys_out && ok > 0) {
        save_keys(keys_out);
    }

    return (fail > 0 && !ignore_errors) ? -1 : 0;
}

static int format_card(void) {
    uint8_t empty[GEN2_BLOCK_SIZE] = {0};
    uint8_t trailer[GEN2_BLOCK_SIZE] = {
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
        0xFF, 0x07, 0x80, 0x69,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
    };

    int ok = 0, fail = 0;
    int last_failure = 0;

    clear_errors();  /* 清空错误列表 */

    printf("Formatting %d blocks |", GEN2_BLOCK_COUNT);
    fflush(stdout);

    for (int b = 0; b < GEN2_BLOCK_COUNT; b++) {
        /* 只在新扇区的第一个块时，如果之前有失败，才重新选择 */
        if (gen2_is_first_block(b) && last_failure) {
            if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) <= 0) {
                printf("x"); fail++;
                add_error(b, GEN2_ERR_AUTH, 1);
                fflush(stdout);
                if (!ignore_errors) {
                    print_error_summary();
                    return -1;
                }
                continue;
            }
            last_failure = 0;
        }

        /* 每个扇区的第一个块需要认证 */
        if (gen2_is_first_block(b)) {
            if (authenticate(b, use_key_b) < 0) {
                printf("x"); fail++;
                last_failure = 1;
                add_error(b, GEN2_ERR_AUTH, 1);
                fflush(stdout);
                if (!ignore_errors) {
                    print_error_summary();
                    return -1;
                }
                continue;
            }
        }

        const uint8_t *data = gen2_is_trailer(b) ? trailer : empty;
        gen2_result_t res = gen2_write_block(pnd, b, data);

        if (res == GEN2_OK) {
            printf("."); ok++;
            last_failure = 0;
        } else {
            printf("x"); fail++;
            last_failure = 1;
            add_error(b, res, 0);
            fflush(stdout);
            if (!ignore_errors) {
                print_error_summary();
                return -1;
            }
        }
        fflush(stdout);
    }

    printf("|\nDone, %d/%d blocks formatted.\n", ok, GEN2_BLOCK_COUNT);

    /* 如果有错误，打印汇总 */
    if (fail > 0) {
        print_error_summary();
    }

    return (fail > 0 && !ignore_errors) ? -1 : 0;
}

int main(int argc, char *argv[]) {
    static struct option long_options[] = {
        {"ignore",               no_argument, &ignore_errors, 1},
        {"dangerous-access-bit", no_argument, &allow_dangerous_access, 1},
        {"verbose",              no_argument, &verbose, 1},
        {"help",                 no_argument, NULL, 'h'},
        {0, 0, 0, 0}
    };

    int opt;
    while ((opt = getopt_long(argc, argv, "Ivh", long_options, NULL)) != -1) {
        switch (opt) {
            case 'I':
                ignore_errors = 1;
                break;
            case 'v':
                verbose = 1;
                break;
            case 'h':
                print_usage(argv[0]);
                return 0;
            case 0:
                /* 长选项已设置 flag */
                break;
            default:
                print_usage(argv[0]);
                return 1;
        }
    }

    /* 位置参数从 argv[optind] 开始 */
    if (argc - optind < 4) {
        print_usage(argv[0]);
        return 1;
    }

    char mode = argv[optind][0];
    char key_type = argv[optind + 1][0];
    char *uid_arg = argv[optind + 2]; (void)uid_arg; /* TODO: 支持指定 UID */
    char *dump_file = argv[optind + 3];
    char *keys_file = (argc > optind + 4) ? argv[optind + 4] : NULL;
    char *keys_out = (argc > optind + 5) ? argv[optind + 5] : NULL;

    if (mode != 'r' && mode != 'w' && mode != 'W' && mode != 'f') {
        fprintf(stderr, "Invalid mode: %c\n", mode);
        print_usage(argv[0]);
        return 1;
    }

    /* key_type 只用于选择密钥类型，忽略大小写 */
    use_key_b = (key_type == 'b' || key_type == 'B');

    init_keys();
    if (keys_file) {
        if (load_keys(keys_file) == 0) {
            has_key_file = 1;
            printf("Loaded keys from: %s\n", keys_file);
        }
    }

    nfc_context *context;
    nfc_init(&context);
    if (!context) {
        fprintf(stderr, "Cannot init libnfc\n");
        return 1;
    }

    pnd = nfc_open(context, NULL);
    if (!pnd) {
        fprintf(stderr, "Cannot open NFC device\n");
        nfc_exit(context);
        return 1;
    }

    printf("NFC reader: %s opened\n", nfc_device_get_name(pnd));

    if (nfc_initiator_init(pnd) < 0) {
        fprintf(stderr, "Cannot init initiator\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }

    if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) <= 0) {
        fprintf(stderr, "No card found\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }

    printf("Found MIFARE Classic card:\n");
    printf("ISO/IEC 14443A (106 kbps) target:\n");
    printf("    ATQA (SENS_RES): %02x  %02x  \n",
           nt.nti.nai.abtAtqa[0], nt.nti.nai.abtAtqa[1]);
    printf("       UID (NFCID1): ");
    gen2_print_hex(nt.nti.nai.abtUid, nt.nti.nai.szUidLen);
    printf("      SAK (SEL_RES): %02x  \n", nt.nti.nai.btSak);

    int result = 0;
    switch (mode) {
        case 'r':
            result = read_card(dump_file);
            break;
        case 'w':
            result = write_card(dump_file, 0, keys_out);
            break;
        case 'W':
            result = write_card(dump_file, 1, keys_out);
            break;
        case 'f':
            result = format_card();
            break;
    }

    nfc_close(pnd);
    nfc_exit(context);

    /* 错误汇总已在各操作函数内部输出 */

    return result;
}
