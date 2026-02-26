/*
 * gen2_block0.c - Gen2 魔术卡 Block 0 写入工具
 *
 * 用法: ./gen2_block0 <dump.mfd>
 *
 * Gen2 卡写入流程:
 *   1. 选择卡片
 *   2. 使用默认密钥认证 block 0
 *   3. 直接写入 block 0 数据
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <nfc/nfc.h>

#define BLOCK_SIZE 16

static const nfc_modulation nmMifare = {
    .nmt = NMT_ISO14443A,
    .nbr = NBR_106,
};

static void print_hex(const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        printf("%02x ", data[i]);
    }
    printf("\n");
}

int main(int argc, char *argv[]) {
    nfc_device *pnd;
    nfc_target nt;
    nfc_context *context;

    if (argc < 2) {
        printf("用法: %s <dump.mfd>\n", argv[0]);
        printf("  dump.mfd - 包含目标 block 0 数据的文件（至少16字节）\n");
        return 1;
    }

    // 读取目标 block 0 数据
    FILE *fp = fopen(argv[1], "rb");
    if (!fp) {
        fprintf(stderr, "无法打开文件: %s\n", argv[1]);
        return 1;
    }

    uint8_t block0[BLOCK_SIZE];
    if (fread(block0, 1, BLOCK_SIZE, fp) != BLOCK_SIZE) {
        fprintf(stderr, "文件太小，需要 %d 字节\n", BLOCK_SIZE);
        fclose(fp);
        return 1;
    }
    fclose(fp);

    // 初始化 libnfc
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
        fprintf(stderr, "初始化失败\n");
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

    printf("当前 UID: ");
    print_hex(nt.nti.nai.abtUid, nt.nti.nai.szUidLen);
    printf("目标数据: ");
    print_hex(block0, BLOCK_SIZE);

    // Gen2 认证 + 写入
    uint8_t abtRx[265];
    int res;

    // 认证命令: 0x60 + block + key(6) + uid(4)
    uint8_t auth_cmd[12] = { 0x60, 0x00 };
    memset(auth_cmd + 2, 0xFF, 6);  // 默认密钥
    memcpy(auth_cmd + 8, nt.nti.nai.abtUid, 4);

    printf("\n认证 block 0...\n");
    res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), 0);

    if (res < 0) {
        printf("认证失败\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }
    printf("认证成功\n");

    // 写入命令: 0xA0 + block + data(16)
    uint8_t write_cmd[BLOCK_SIZE + 2] = { 0xA0, 0x00 };
    memcpy(write_cmd + 2, block0, BLOCK_SIZE);

    printf("写入 block 0...\n");
    res = nfc_initiator_transceive_bytes(pnd, write_cmd, BLOCK_SIZE + 2, abtRx, sizeof(abtRx), 0);

    if (res < 0) {
        printf("写入失败\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }
    printf("写入成功\n");

    // 验证新 UID
    usleep(100000);
    nfc_initiator_deselect_target(pnd);
    usleep(100000);

    if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) > 0) {
        printf("\n新 UID: ");
        print_hex(nt.nti.nai.abtUid, nt.nti.nai.szUidLen);

        if (memcmp(nt.nti.nai.abtUid, block0, 4) == 0) {
            printf("✓ UID 验证成功\n");
        } else {
            printf("✗ UID 不匹配\n");
        }
    }

    nfc_close(pnd);
    nfc_exit(context);

    return 0;
}
