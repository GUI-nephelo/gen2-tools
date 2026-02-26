/*
 * nfc-mfgen2.c - Gen2 MIFARE 魔术卡读写工具
 *
 * 用法 (对齐 nfc-mfclassic):
 *   nfc-mfgen2 r|w|W|f a|b u|U<uid> <dump.mfd> [keys.mfd]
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
#include <nfc/nfc.h>

#define BLOCK_SIZE 16
#define SECTOR_COUNT 16
#define BLOCK_COUNT 64

static const nfc_modulation nmMifare = {
    .nmt = NMT_ISO14443A,
    .nbr = NBR_106,
};

static nfc_device *pnd = NULL;
static nfc_target nt;
static uint8_t sector_keys[SECTOR_COUNT][6];
static int tolerant = 0;

static const uint8_t default_key[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
static uint8_t dump_data[BLOCK_COUNT * BLOCK_SIZE];

static void print_hex(const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        printf("%02x ", data[i]);
    }
    printf("\n");
}

static void print_usage(const char *prog) {
    printf("Usage: %s f|r|w|W a|A|b|B u|U<01ab23cd> <dump.mfd> [<keys.mfd>]\n", prog);
    printf("\n");
    printf("  f|r|w|W     - Format (f) or Read (r) or Write data (w) or Write all (W)\n");
    printf("                w = write data blocks only (protect block 0-2)\n");
    printf("                W = write all blocks including block 0 (Gen2 card required)\n");
    printf("  a|A|b|B     - Use A or B keys; Halt on errors (a|b) or tolerate (A|B)\n");
    printf("  u|U<uid>    - Use any uid (u) or specific uid (U01ab23cd)\n");
    printf("  <dump.mfd>  - MiFare Dump file\n");
    printf("  [<keys.mfd>]- Optional key file\n");
    printf("\n");
    printf("Examples:\n");
    printf("  %s r a u card.mfd           # Read card\n", prog);
    printf("  %s w a u card.mfd           # Write data (protect UID)\n", prog);
    printf("  %s W a u newcard.mfd        # Write all (change UID)\n", prog);
    printf("  %s f a u dummy.mfd          # Format card\n", prog);
}

static void init_keys(void) {
    for (int i = 0; i < SECTOR_COUNT; i++) {
        memcpy(sector_keys[i], default_key, 6);
    }
}

static int load_keys(const char *filename) {
    FILE *fp = fopen(filename, "rb");
    if (!fp) return -1;

    uint8_t block[BLOCK_SIZE];
    for (int sector = 0; sector < SECTOR_COUNT; sector++) {
        int trailer = sector * 4 + 3;
        fseek(fp, trailer * BLOCK_SIZE, SEEK_SET);
        if (fread(block, 1, BLOCK_SIZE, fp) == BLOCK_SIZE) {
            memcpy(sector_keys[sector], block, 6);
        }
    }
    fclose(fp);
    return 0;
}

static int get_sector(int block) {
    return block / 4;
}

static int is_trailer(int block) {
    return (block % 4) == 3;
}

static int authenticate(int block, int use_key_b) {
    uint8_t abtRx[265];
    uint8_t auth_cmd[12];

    int sector = get_sector(block);
    auth_cmd[0] = use_key_b ? 0x61 : 0x60;
    auth_cmd[1] = block;
    memcpy(auth_cmd + 2, sector_keys[sector], 6);
    memcpy(auth_cmd + 8, nt.nti.nai.abtUid, 4);

    int res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), 0);
    return res >= 0 ? 0 : -1;
}

static int read_block(int block, uint8_t *data) {
    uint8_t abtRx[265];
    uint8_t cmd[] = { 0x30, block };

    int res = nfc_initiator_transceive_bytes(pnd, cmd, 2, abtRx, sizeof(abtRx), 0);
    if (res >= BLOCK_SIZE) {
        memcpy(data, abtRx, BLOCK_SIZE);
        return 0;
    }
    return -1;
}

static int write_block(int block, const uint8_t *data) {
    uint8_t abtRx[265];
    uint8_t cmd[BLOCK_SIZE + 2];

    cmd[0] = 0xA0;
    cmd[1] = block;
    memcpy(cmd + 2, data, BLOCK_SIZE);

    int res = nfc_initiator_transceive_bytes(pnd, cmd, BLOCK_SIZE + 2, abtRx, sizeof(abtRx), 0);
    return res >= 0 ? 0 : -1;
}

static int reconnect(void) {
    nfc_initiator_deselect_target(pnd);
    usleep(50000);
    if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) <= 0) {
        return -1;
    }
    return 0;
}

static int read_card(const char *filename) {
    int ok = 0, fail = 0;

    printf("Reading out %d blocks |", BLOCK_COUNT);
    fflush(stdout);

    for (int b = 0; b < BLOCK_COUNT; b++) {
        if (b > 0 && (b % 4 == 0)) {
            if (reconnect() < 0) { printf("x"); fail++; continue; }
        }

        if (authenticate(b, 0) < 0) {
            if (authenticate(b, 1) < 0) {
                printf("x"); fail++;
                memset(dump_data + b * BLOCK_SIZE, 0, BLOCK_SIZE);
                fflush(stdout);
                continue;
            }
        }

        if (read_block(b, dump_data + b * BLOCK_SIZE) == 0) {
            printf("."); ok++;
        } else {
            printf("x"); fail++;
            memset(dump_data + b * BLOCK_SIZE, 0, BLOCK_SIZE);
        }
        fflush(stdout);
    }

    printf("|\nDone, %d of %d blocks read.\n", ok, BLOCK_COUNT);

    if (fail > 0 && !tolerant) {
        return -1;
    }

    FILE *fp = fopen(filename, "wb");
    if (!fp) {
        fprintf(stderr, "Cannot create %s\n", filename);
        return -1;
    }
    fwrite(dump_data, 1, sizeof(dump_data), fp);
    fclose(fp);
    printf("Writing data to file: %s ...Done.\n", filename);

    return 0;
}

static int write_card(const char *filename, int write_uid) {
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

    int ok = 0, fail = 0, skip = 0;

    printf("Writing %d blocks |", BLOCK_COUNT);
    fflush(stdout);

    for (int b = 0; b < BLOCK_COUNT; b++) {
        if (!write_uid && b <= 2) {
            printf("s"); skip++;
            fflush(stdout);
            continue;
        }

        if (b > 0 && (b % 4 == 0)) {
            if (reconnect() < 0) { printf("x"); fail++; continue; }
        }

        if (authenticate(b, 0) < 0 && authenticate(b, 1) < 0) {
            printf("x"); fail++;
            fflush(stdout);
            if (!tolerant) return -1;
            continue;
        }

        if (write_block(b, dump_data + b * BLOCK_SIZE) == 0) {
            printf("."); ok++;
        } else {
            printf("x"); fail++;
            if (!tolerant) return -1;
        }
        fflush(stdout);
    }

    printf("|\nDone, %d of %d blocks written.\n", ok + skip, BLOCK_COUNT);

    if (write_uid && ok > 0) {
        usleep(100000);
        if (reconnect() == 0) {
            printf("\nNew UID: ");
            print_hex(nt.nti.nai.abtUid, nt.nti.nai.szUidLen);
            if (memcmp(nt.nti.nai.abtUid, dump_data, 4) == 0) {
                printf("UID verified OK!\n");
            }
        }
    }

    return (fail > 0 && !tolerant) ? -1 : 0;
}

static int format_card(void) {
    uint8_t empty[BLOCK_SIZE] = {0};
    uint8_t trailer[BLOCK_SIZE] = {
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
        0xFF, 0x07, 0x80, 0x69,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
    };

    int ok = 0, fail = 0;

    printf("Formatting %d blocks |", BLOCK_COUNT);
    fflush(stdout);

    for (int b = 0; b < BLOCK_COUNT; b++) {
        if (b > 0 && (b % 4 == 0)) {
            if (reconnect() < 0) { printf("x"); fail++; continue; }
        }

        if (authenticate(b, 0) < 0 && authenticate(b, 1) < 0) {
            printf("x"); fail++;
            fflush(stdout);
            if (!tolerant) continue;
            continue;
        }

        const uint8_t *data = is_trailer(b) ? trailer : empty;
        if (write_block(b, data) == 0) {
            printf("."); ok++;
        } else {
            printf("x"); fail++;
        }
        fflush(stdout);
    }

    printf("|\nDone, %d/%d blocks formatted.\n", ok, BLOCK_COUNT);
    return (fail > 0 && !tolerant) ? -1 : 0;
}

int main(int argc, char *argv[]) {
    if (argc < 5) {
        print_usage(argv[0]);
        return 1;
    }

    char mode = argv[1][0];
    char key_type = argv[2][0];
    char *uid_arg = argv[3];
    char *dump_file = argv[4];
    char *keys_file = (argc > 5) ? argv[5] : NULL;

    if (mode != 'r' && mode != 'w' && mode != 'W' && mode != 'f') {
        fprintf(stderr, "Invalid mode: %c\n", mode);
        print_usage(argv[0]);
        return 1;
    }

    tolerant = (key_type == 'A' || key_type == 'B');

    init_keys();
    if (keys_file) {
        load_keys(keys_file);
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
    print_hex(nt.nti.nai.abtUid, nt.nti.nai.szUidLen);
    printf("      SAK (SEL_RES): %02x  \n", nt.nti.nai.btSak);

    int result = 0;
    switch (mode) {
        case 'r':
            result = read_card(dump_file);
            break;
        case 'w':
            result = write_card(dump_file, 0);
            break;
        case 'W':
            result = write_card(dump_file, 1);
            break;
        case 'f':
            result = format_card();
            break;
    }

    nfc_close(pnd);
    nfc_exit(context);

    return result;
}
