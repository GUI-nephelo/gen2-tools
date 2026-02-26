#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <nfc/nfc.h>

static const nfc_modulation nmMifare = {
    .nmt = NMT_ISO14443A,
    .nbr = NBR_106,
};

#define BLOCK_SIZE 16
#define SECTOR_COUNT 16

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

    // 初始化libnfc
    nfc_init(&context);
    if (context == NULL) {
        fprintf(stderr, "无法初始化libnfc\n");
        return 1;
    }

    // 打开NFC设备
    pnd = nfc_open(context, NULL);
    if (pnd == NULL) {
        fprintf(stderr, "无法打开NFC设备\n");
        nfc_exit(context);
        return 1;
    }

    printf("NFC设备: %s 已打开\n", nfc_device_get_name(pnd));

    // 设置为发起者模式
    if (nfc_initiator_init(pnd) < 0) {
        fprintf(stderr, "无法初始化发起者模式\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }

    // 选择目标卡片
    if (nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt) <= 0) {
        fprintf(stderr, "未检测到卡片\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }

    printf("检测到Mifare卡片, UID: ");
    print_hex(nt.nti.nai.abtUid, nt.nti.nai.szUidLen);

    // 读取源文件的Block 0
    FILE *fp = fopen(argv[1] ? argv[1] : "byd_A.mfd", "rb");
    if (!fp) {
        fprintf(stderr, "无法打开MFD文件\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }

    uint8_t block0_data[BLOCK_SIZE];
    if (fread(block0_data, 1, BLOCK_SIZE, fp) != BLOCK_SIZE) {
        fprintf(stderr, "读取Block 0失败\n");
        fclose(fp);
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }
    fclose(fp);

    printf("目标Block 0数据: ");
    print_hex(block0_data, BLOCK_SIZE);

    // CUID卡特殊命令 - 尝试多种解锁方式
    printf("\n=== 尝试CUID卡解锁命令 ===\n");

    uint8_t abtRx[265];
    int res;

    // 方式1: 标准CUID解锁命令
    printf("\n方式1: 尝试标准CUID解锁...\n");
    uint8_t unlock_cmd1[] = { 0x40, 0x00 };  // 后门命令
    res = nfc_initiator_transceive_bytes(pnd, unlock_cmd1, 2, abtRx, sizeof(abtRx), 0);
    if (res > 0) {
        printf("解锁命令1响应: ");
        print_hex(abtRx, res);
    } else {
        printf("解锁命令1失败\n");
    }

    // 方式2: 另一种解锁序列
    printf("\n方式2: 尝试替代解锁命令...\n");
    uint8_t unlock_cmd2[] = { 0x43, 0x00 };
    res = nfc_initiator_transceive_bytes(pnd, unlock_cmd2, 2, abtRx, sizeof(abtRx), 0);
    if (res > 0) {
        printf("解锁命令2响应: ");
        print_hex(abtRx, res);
    } else {
        printf("解锁命令2失败\n");
    }

    // 方式3: FUID/UUID卡可能使用不同的命令
    printf("\n方式3: 尝试其他后门命令...\n");
    uint8_t unlock_cmd3[] = { 0x50, 0x00, 0x00, 0x00 };
    res = nfc_initiator_transceive_bytes(pnd, unlock_cmd3, 4, abtRx, sizeof(abtRx), 0);
    if (res > 0) {
        printf("解锁命令3响应: ");
        print_hex(abtRx, res);
    } else {
        printf("解锁命令3失败\n");
    }

    // 尝试使用默认密钥A认证
    printf("\n=== 尝试使用默认密钥认证 ===\n");
    uint8_t default_key[] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    uint8_t auth_cmd[] = { 0x60, 0x00 };  // 0x60 = Auth A, Block 0
    uint8_t auth_data[12];
    memcpy(auth_data, auth_cmd, 2);
    memcpy(auth_data + 2, default_key, 6);
    memcpy(auth_data + 8, nt.nti.nai.abtUid, 4);

    printf("发送认证命令...\n");
    res = nfc_initiator_transceive_bytes(pnd, auth_data, 12, abtRx, sizeof(abtRx), 0);
    if (res >= 0) {
        printf("认证成功！\n");

        // 尝试写入Block 0
        printf("\n=== 尝试写入Block 0 ===\n");
        uint8_t write_cmd[BLOCK_SIZE + 2];
        write_cmd[0] = 0xA0;  // Write命令
        write_cmd[1] = 0x00;  // Block 0
        memcpy(write_cmd + 2, block0_data, BLOCK_SIZE);

        printf("发送写入命令...\n");
        res = nfc_initiator_transceive_bytes(pnd, write_cmd, BLOCK_SIZE + 2, abtRx, sizeof(abtRx), 0);
        if (res >= 0) {
            printf("写入成功！响应: ");
            print_hex(abtRx, res > 0 ? res : 1);

            // 重新选择卡片并读取验证
            nfc_initiator_deselect_target(pnd);
            sleep(1);
            nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt);
            printf("\n新UID: ");
            print_hex(nt.nti.nai.abtUid, nt.nti.nai.szUidLen);
        } else {
            printf("写入失败 - 这可能不是CUID卡，或者Block 0被永久锁定\n");
        }
    } else {
        printf("认证失败 - 可能需要正确的密钥\n");
    }

    nfc_close(pnd);
    nfc_exit(context);

    return 0;
}
