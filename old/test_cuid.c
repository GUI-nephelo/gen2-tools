#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <nfc/nfc.h>

#define BLOCK_SIZE 16
#define MAX_FRAME_LEN 264

static const nfc_modulation nmMifare = {
    .nmt = NMT_ISO14443A,
    .nbr = NBR_106,
};

static void print_hex(const char *label, const uint8_t *data, size_t len) {
    printf("%s", label);
    for (size_t i = 0; i < len; i++) {
        printf("%02x ", data[i]);
    }
    printf("\n");
}

// 发送原始命令
static int send_cmd(nfc_device *pnd, uint8_t *cmd, size_t cmd_len, uint8_t *resp, size_t *resp_len) {
    int res = nfc_initiator_transceive_bytes(pnd, cmd, cmd_len, resp, MAX_FRAME_LEN, 0);
    if (res < 0) {
        return -1;
    }
    *resp_len = res;
    return 0;
}

// HALT命令
static void halt_card(nfc_device *pnd) {
    uint8_t halt[] = { 0x50, 0x00, 0x00, 0x00 }; // CRC will be added
    uint8_t resp[MAX_FRAME_LEN];
    size_t resp_len;
    send_cmd(pnd, halt, 4, resp, &resp_len);
}

int main(int argc, char *argv[]) {
    nfc_device *pnd;
    nfc_target nt;
    nfc_context *context;

    nfc_init(&context);
    if (context == NULL) {
        fprintf(stderr, "无法初始化libnfc\n");
        return 1;
    }

    pnd = nfc_open(context, NULL);
    if (pnd == NULL) {
        fprintf(stderr, "无法打开NFC设备\n");
        nfc_exit(context);
        return 1;
    }

    printf("NFC设备: %s\n", nfc_device_get_name(pnd));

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

    uint8_t uid[4];
    memcpy(uid, nt.nti.nai.abtUid, 4);
    print_hex("当前UID: ", uid, 4);

    printf("\n========== CUID卡检测测试 ==========\n\n");

    // 读取源文件Block 0
    char *filename = argc > 1 ? argv[1] : getenv("HOME");
    char filepath[256];
    if (argc > 1) {
        strncpy(filepath, filename, sizeof(filepath)-1);
    } else {
        snprintf(filepath, sizeof(filepath), "%s/byd_A.mfd", getenv("HOME"));
    }

    FILE *fp = fopen(filepath, "rb");
    if (!fp) {
        fprintf(stderr, "无法打开文件: %s\n", filepath);
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }

    uint8_t target_block0[BLOCK_SIZE];
    fread(target_block0, 1, BLOCK_SIZE, fp);
    fclose(fp);

    print_hex("目标Block 0: ", target_block0, BLOCK_SIZE);

    uint8_t abtRx[MAX_FRAME_LEN];
    size_t szRx;
    int cuid_detected = 0;

    // ====== 测试1: CUID后门命令 ======
    printf("\n[测试1] CUID后门解锁命令\n");

    // HALT然后重新选择
    halt_card(pnd);
    usleep(50000);
    nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt);

    // CUID解锁: 0x40 + 0x43 序列
    uint8_t cmd_40[] = { 0x40 };
    if (send_cmd(pnd, cmd_40, 1, abtRx, &szRx) == 0) {
        printf("  0x40 响应: ");
        print_hex("", abtRx, szRx);

        if (abtRx[0] == 0x0A) {  // ACK
            uint8_t cmd_43[] = { 0x43 };
            if (send_cmd(pnd, cmd_43, 1, abtRx, &szRx) == 0) {
                printf("  0x43 响应: ");
                print_hex("", abtRx, szRx);
                if (abtRx[0] == 0x0A) {
                    printf("  >>> 检测到CUID卡！后门已解锁 <<<\n");
                    cuid_detected = 1;
                }
            }
        }
    } else {
        printf("  后门命令无响应 - 不是标准CUID卡\n");
    }

    // ====== 测试2: 直接写入Block 0 (使用默认密钥) ======
    printf("\n[测试2] 使用默认密钥尝试写入Block 0\n");

    // 重新选择
    halt_card(pnd);
    usleep(50000);
    nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt);
    memcpy(uid, nt.nti.nai.abtUid, 4);

    // 使用nfc-mfclassic风格写入
    uint8_t default_key[] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

    // 构造认证命令 (需要CRC)
    // 使用libnfc的内置功能
    printf("  使用默认密钥 FFFFFFFFFFFF 认证Sector 0...\n");

    // 手动构造Mifare命令
    uint8_t auth_cmd[2] = { 0x60, 0x03 };  // Auth A, Block 3 (sector trailer)

    // 使用nfc工具的底层发送
    // 这里我们依赖nfc_initiator_transceive_bytes会自动加CRC

    printf("\n[测试3] 检查Block 0写入保护\n");

    // 尝试读取Block 0当前值
    uint8_t read_cmd[] = { 0x30, 0x00 };
    if (send_cmd(pnd, read_cmd, 2, abtRx, &szRx) == 0 && szRx == 16) {
        print_hex("  当前Block 0: ", abtRx, 16);
    } else {
        printf("  读取Block 0失败(需要先认证)\n");
    }

    // ====== 测试4: 尝试使用已知密钥 ======
    printf("\n[测试4] 使用byd_keys.mfd中的密钥\n");

    char keyfile[256];
    snprintf(keyfile, sizeof(keyfile), "%s/byd_keys.mfd", getenv("HOME"));
    fp = fopen(keyfile, "rb");
    if (fp) {
        // 读取Sector 0的密钥A (位于Block 3的前6字节)
        fseek(fp, 3 * 16, SEEK_SET);
        uint8_t sector0_keyA[6];
        fread(sector0_keyA, 1, 6, fp);
        fclose(fp);
        print_hex("  Sector 0 密钥A: ", sector0_keyA, 6);

        // 如果不是默认密钥，尝试用这个密钥
        if (memcmp(sector0_keyA, default_key, 6) != 0) {
            printf("  检测到非默认密钥，但这张卡可能使用的是默认密钥\n");
        }
    }

    // ====== 结论 ======
    printf("\n========== 测试结论 ==========\n\n");

    if (cuid_detected) {
        printf("✓ 这是一张CUID卡，可以使用后门命令写入Block 0\n");
        printf("  使用命令: nfc-mfclassic W a u <file.mfd>\n");
    } else {
        printf("✗ 后门命令无响应\n");
        printf("  这可能是:\n");
        printf("  - 普通Mifare 1K卡 (Block 0永久锁定)\n");
        printf("  - FUID/UUID卡 (一次性写入UID)\n");
        printf("  - 某些特殊克隆卡 (需要特定解锁序列)\n\n");

        printf("  建议:\n");
        printf("  1. 如果卡片标签写着'CUID'或'UID', 可能需要不同的解锁方式\n");
        printf("  2. 如果是FUID卡，只能写入一次UID\n");
        printf("  3. 如果应用只需要数据块，60/64块写入已足够\n");
    }

    nfc_close(pnd);
    nfc_exit(context);
    return 0;
}
