/*
 * gen2-block0.c - Gen2 魔术卡 Block 0 写入工具 (重构版)
 *
 * 用法: ./gen2-block0 <dump.mfd>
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

int main(int argc, char *argv[]) {
    nfc_device *pnd;
    nfc_target nt;
    nfc_context *context;

    if (argc < 2) {
        printf("用法: %s <dump.mfd>\n", argv[0]);
        printf("  dump.mfd - 包含目标 block 0 数据的文件（至少16字节）\n");
        return 1;
    }

    /* 读取目标 block 0 数据 */
    FILE *fp = fopen(argv[1], "rb");
    if (!fp) {
        fprintf(stderr, "无法打开文件: %s\n", argv[1]);
        return 1;
    }

    uint8_t block0[GEN2_BLOCK_SIZE];
    if (fread(block0, 1, GEN2_BLOCK_SIZE, fp) != GEN2_BLOCK_SIZE) {
        fprintf(stderr, "文件太小，需要 %d 字节\n", GEN2_BLOCK_SIZE);
        fclose(fp);
        return 1;
    }
    fclose(fp);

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

    printf("NFC 设备: %s\n", nfc_device_get_name(pnd));

    if (nfc_initiator_init(pnd) < 0) {
        fprintf(stderr, "初始化失败\n");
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

    printf("当前 UID: ");
    gen2_print_hex(nt.nti.nai.abtUid, nt.nti.nai.szUidLen);
    printf("目标数据: ");
    gen2_print_hex(block0, GEN2_BLOCK_SIZE);

    /* === 使用共享库函数写入 Block 0 === */
    printf("\n写入 block 0...\n");
    gen2_result_t res = gen2_auth_and_write(pnd, 0, GEN2_DEFAULT_KEY,
                                             nt.nti.nai.abtUid, block0);

    if (res != GEN2_OK) {
        printf("写入失败: %s\n", gen2_strerror(res));
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }
    printf("写入成功\n");

    /* 验证新 UID */
    usleep(100000);
    nfc_initiator_deselect_target(pnd);
    usleep(100000);

    if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) > 0) {
        printf("\n新 UID: ");
        gen2_print_hex(nt.nti.nai.abtUid, nt.nti.nai.szUidLen);

        if (memcmp(nt.nti.nai.abtUid, block0, GEN2_UID_SIZE) == 0) {
            printf("UID 验证成功\n");
        } else {
            printf("UID 不匹配\n");
        }
    }

    nfc_close(pnd);
    nfc_exit(context);

    return 0;
}
