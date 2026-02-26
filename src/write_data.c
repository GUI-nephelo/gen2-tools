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

static void print_hex(const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        printf("%02x ", data[i]);
    }
    printf("\n");
}

// 认证并写入块
static int authenticate_and_write(nfc_device *pnd, uint8_t block_num,
                                   const uint8_t *key, const uint8_t *uid,
                                   const uint8_t *data) {
    uint8_t abtRx[265];
    int res;

    // 构造认证命令: 60/61 + block + key(6) + uid(4)
    uint8_t auth_cmd[12];
    auth_cmd[0] = 0x60;  // Auth A
    auth_cmd[1] = block_num;
    memcpy(auth_cmd + 2, key, 6);
    memcpy(auth_cmd + 8, uid, 4);

    printf("认证块 %d...", block_num);
    res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), 0);

    if (res < 0) {
        // 尝试 Key B
        auth_cmd[0] = 0x61;  // Auth B
        res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), 0);
        if (res < 0) {
            printf("失败\n");
            return -1;
        }
    }
    printf("成功\n");

    // 构造写入命令: A0 + block + data(16)
    uint8_t write_cmd[BLOCK_SIZE + 2];
    write_cmd[0] = 0xA0;
    write_cmd[1] = block_num;
    memcpy(write_cmd + 2, data, BLOCK_SIZE);

    printf("写入块 %d...", block_num);
    res = nfc_initiator_transceive_bytes(pnd, write_cmd, BLOCK_SIZE + 2, abtRx, sizeof(abtRx), 0);

    if (res >= 0) {
        printf("成功\n");
        return 0;
    } else {
        printf("失败\n");
        return -1;
    }
}

// 读取块
static int read_block_with_auth(nfc_device *pnd, uint8_t block_num,
                                  const uint8_t *key, const uint8_t *uid,
                                  uint8_t *data) {
    uint8_t abtRx[265];
    int res;

    // 认证
    uint8_t auth_cmd[12];
    auth_cmd[0] = 0x60;
    auth_cmd[1] = block_num;
    memcpy(auth_cmd + 2, key, 6);
    memcpy(auth_cmd + 8, uid, 4);

    res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), 0);
    if (res < 0) {
        auth_cmd[0] = 0x61;
        res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), 0);
        if (res < 0) return -1;
    }

    // 读取
    uint8_t read_cmd[] = { 0x30, block_num };
    res = nfc_initiator_transceive_bytes(pnd, read_cmd, 2, abtRx, sizeof(abtRx), 0);

    if (res >= BLOCK_SIZE) {
        memcpy(data, abtRx, BLOCK_SIZE);
        return 0;
    }
    return -1;
}

int main(int argc, char *argv[]) {
    nfc_device *pnd;
    nfc_target nt;
    nfc_context *context;

    printf("=== MIFARE 数据写入工具 (Gen2 魔术卡) ===\n\n");

    if (argc < 3) {
        printf("用法: %s <块号> <数据文件|hex字符串> [密钥A]\n", argv[0]);
        printf("\n示例:\n");
        printf("  %s 4 data.bin                    # 写入块4（从文件）\n", argv[0]);
        printf("  %s 0 \"11 22 33 44 66 08 04 00\"   # 写入块0（hex字符串）\n", argv[0]);
        printf("  %s 1 data.bin FFFFFFFFFFFF       # 指定密钥A\n", argv[0]);
        printf("\n注意:\n");
        printf("  - 块0-2: 制造商区（仅 Gen2 魔术卡可写）\n");
        printf("  - 块3,7,11...: Sector Trailer（包含密钥，谨慎写入）\n");
        printf("  - 其他块: 数据区\n");
        return 1;
    }

    int block_num = atoi(argv[1]);
    uint8_t block_data[BLOCK_SIZE];
    uint8_t key[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

    // 解析数据
    if (argc > 3 && strlen(argv[3]) == 12) {
        // 可能是 hex 密钥
        for (int i = 0; i < 6; i++) {
            unsigned int byte;
            sscanf(argv[3] + i*2, "%2x", &byte);
            key[i] = byte;
        }
    }

    // 读取或解析数据
    FILE *fp = fopen(argv[2], "rb");
    if (fp) {
        size_t bytes_read = fread(block_data, 1, BLOCK_SIZE, fp);
        fclose(fp);
        if (bytes_read < BLOCK_SIZE) {
            fprintf(stderr, "数据文件太小: %zu bytes (需要 %d bytes)\n", bytes_read, BLOCK_SIZE);
            return 1;
        }
    } else {
        // 尝试作为 hex 字符串解析
        char *str = strdup(argv[2]);
        char *token = strtok(str, " ");
        int count = 0;
        while (token && count < BLOCK_SIZE) {
            unsigned int byte;
            if (sscanf(token, "%2x", &byte) == 1) {
                block_data[count++] = byte;
            }
            token = strtok(NULL, " ");
        }
        free(str);
        if (count < BLOCK_SIZE) {
            fprintf(stderr, "无效的数据: %s\n", argv[2]);
            return 1;
        }
    }

    printf("目标块: %d\n", block_num);
    printf("数据:   ");
    print_hex(block_data, BLOCK_SIZE);
    printf("密钥A:  ");
    print_hex(key, 6);
    printf("\n");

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

    printf("NFC 设备: %s\n\n", nfc_device_get_name(pnd));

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

    printf("检测到卡片, UID: ");
    print_hex(nt.nti.nai.abtUid, nt.nti.nai.szUidLen);
    printf("\n");

    // 写入数据
    printf("=== 开始写入 ===\n");
    if (authenticate_and_write(pnd, block_num, key, nt.nti.nai.abtUid, block_data) < 0) {
        fprintf(stderr, "\n写入失败！可能原因:\n");
        fprintf(stderr, "  1. 密钥不正确\n");
        fprintf(stderr, "  2. 该块是只读的（非魔术卡的 block 0-2）\n");
        fprintf(stderr, "  3. 卡片访问控制位不允许写入\n");
        nfc_close(pnd);
        nfc_exit(context);
        return 1;
    }

    // 验证写入
    printf("\n=== 验证写入 ===\n");
    nfc_initiator_deselect_target(pnd);
    usleep(200000);
    nfc_initiator_select_passive_target(pnd, nmMifare, NULL, 0, &nt);

    uint8_t read_data[BLOCK_SIZE];
    if (read_block_with_auth(pnd, block_num, key, nt.nti.nai.abtUid, read_data) == 0) {
        printf("块 %d 当前内容: ", block_num);
        print_hex(read_data, BLOCK_SIZE);

        if (memcmp(read_data, block_data, BLOCK_SIZE) == 0) {
            printf("\n✓ 验证成功: 数据匹配!\n");
        } else {
            printf("\n✗ 验证失败: 数据不匹配\n");
        }
    } else {
        printf("读取验证失败\n");
    }

    nfc_close(pnd);
    nfc_exit(context);

    return 0;
}
