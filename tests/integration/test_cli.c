/*
 * test_cli.c - 命令行参数集成测试
 *
 * 测试 nfc-mfgen2, gen2-data, gen2-block0 的命令行参数处理
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <libgen.h>
#include <linux/limits.h>

#define MAX_OUTPUT 4096

/* 测试统计 */
static int total_tests = 0;
static int passed_tests = 0;
static int failed_tests = 0;

/* 辅助函数: 执行命令并捕获输出和返回码 */
typedef struct {
    int exit_code;
    char stdout_output[MAX_OUTPUT];
    char stderr_output[MAX_OUTPUT];
} CommandResult;

CommandResult run_command(const char *command) {
    CommandResult result = {0};
    result.exit_code = -1;
    result.stdout_output[0] = '\0';
    result.stderr_output[0] = '\0';

    /* 创建临时文件来捕获输出 */
    char stdout_file[] = "/tmp/test_cli_stdout_XXXXXX";
    char stderr_file[] = "/tmp/test_cli_stderr_XXXXXX";

    int fd_stdout = mkstemp(stdout_file);
    int fd_stderr = mkstemp(stderr_file);

    if (fd_stdout < 0 || fd_stderr < 0) {
        if (fd_stdout >= 0) { close(fd_stdout); unlink(stdout_file); }
        if (fd_stderr >= 0) { close(fd_stderr); unlink(stderr_file); }
        return result;
    }
    close(fd_stdout);
    close(fd_stderr);

    /* 构建完整命令 */
    char full_cmd[1024];
    snprintf(full_cmd, sizeof(full_cmd), "%s > %s 2> %s", command, stdout_file, stderr_file);

    /* 执行命令 */
    result.exit_code = system(full_cmd);
    if (WIFEXITED(result.exit_code)) {
        result.exit_code = WEXITSTATUS(result.exit_code);
    } else {
        result.exit_code = -1;
    }

    /* 读取输出 */
    FILE *fp = fopen(stdout_file, "r");
    if (fp) {
        fread(result.stdout_output, 1, MAX_OUTPUT - 1, fp);
        result.stdout_output[MAX_OUTPUT - 1] = '\0';
        fclose(fp);
    }

    fp = fopen(stderr_file, "r");
    if (fp) {
        fread(result.stderr_output, 1, MAX_OUTPUT - 1, fp);
        result.stderr_output[MAX_OUTPUT - 1] = '\0';
        fclose(fp);
    }

    /* 清理临时文件 */
    unlink(stdout_file);
    unlink(stderr_file);

    return result;
}

/* 辅助函数: 检查字符串是否包含子串 */
int output_contains(CommandResult *result, const char *needle) {
    return strstr(result->stdout_output, needle) != NULL ||
           strstr(result->stderr_output, needle) != NULL;
}

/* 测试宏 */
#define RUN_TEST(name, fn) do { \
    total_tests++; \
    printf("  [%02d] %s... ", total_tests, name); \
    if (fn()) { \
        passed_tests++; \
        printf("PASS\n"); \
    } else { \
        failed_tests++; \
        printf("FAIL\n"); \
    } \
} while(0)

/* ========== nfc-mfgen2 测试 ========== */
int test_nfc_mfgen2_no_args(void) {
    CommandResult r = run_command("bin/nfc-mfgen2 2>&1");
    /* 无参数应显示用法并返回非零 */
    return (r.exit_code != 0) && (output_contains(&r, "Usage") || output_contains(&r, "用法") || output_contains(&r, "命令"));
}

int test_nfc_mfgen2_help(void) {
    CommandResult r = run_command("bin/nfc-mfgen2 --help 2>&1");
    /* --help 应显示用法 */
    return output_contains(&r, "Usage") || output_contains(&r, "用法") || output_contains(&r, "命令");
}

int test_nfc_mfgen2_invalid_mode(void) {
    CommandResult r = run_command("bin/nfc-mfgen2 x a u test.mfd 2>&1");
    /* 无效模式应报错 */
    return r.exit_code != 0 && (output_contains(&r, "Invalid") || output_contains(&r, "无效") || output_contains(&r, "用法"));
}

int test_nfc_mfgen2_missing_file(void) {
    CommandResult r = run_command("bin/nfc-mfgen2 r a u 2>&1");
    /* 缺少文件参数应显示用法 */
    return r.exit_code != 0;
}

int test_nfc_mfgen2_too_few_args(void) {
    CommandResult r = run_command("bin/nfc-mfgen2 r a 2>&1");
    /* 参数不足应显示用法 */
    return r.exit_code != 0 && (output_contains(&r, "Usage") || output_contains(&r, "用法"));
}

/* ========== gen2-data 测试 ========== */
int test_gen2_data_no_args(void) {
    CommandResult r = run_command("bin/gen2-data 2>&1");
    /* 无参数应显示用法 */
    return r.exit_code != 0 && (output_contains(&r, "用法") || output_contains(&r, "块号"));
}

int test_gen2_data_help_output(void) {
    CommandResult r = run_command("bin/gen2-data 2>&1");
    /* 应包含示例说明 */
    return output_contains(&r, "块号") || output_contains(&r, "示例");
}

int test_gen2_data_one_arg(void) {
    CommandResult r = run_command("bin/gen2-data 4 2>&1");
    /* 只有一个参数应显示用法 */
    return r.exit_code != 0;
}

/* ========== gen2-block0 测试 ========== */
int test_gen2_block0_no_args(void) {
    CommandResult r = run_command("bin/gen2-block0 2>&1");
    /* 无参数应显示用法 */
    return r.exit_code != 0 && (output_contains(&r, "用法") || output_contains(&r, "dump.mfd"));
}

int test_gen2_block0_missing_file(void) {
    CommandResult r = run_command("bin/gen2-block0 nonexistent.bin 2>&1");
    /* 文件不存在应报错 */
    return r.exit_code != 0 && (output_contains(&r, "无法打开") || output_contains(&r, "No such") || output_contains(&r, "not found"));
}

int test_gen2_block0_help_output(void) {
    CommandResult r = run_command("bin/gen2-block0 2>&1");
    /* 应包含 dump.mfd 说明 */
    return output_contains(&r, "dump.mfd") || output_contains(&r, "block 0") || output_contains(&r, ".mfd");
}

/* ========== 主函数 ========== */
int main(int argc, char *argv[]) {
    char *original_dir = getcwd(NULL, 0);

    /* 检查是否需要切换到项目根目录 */
    /* 如果在 tests/integration 目录下运行，切换到项目根目录 */
    if (original_dir && strstr(original_dir, "/tests/integration")) {
        if (chdir("../..") != 0) {
            fprintf(stderr, "无法切换到项目根目录\n");
            free(original_dir);
            return 1;
        }
        free(original_dir);
        original_dir = getcwd(NULL, 0);
    }

    printf("=====================================\n");
    printf("  gen2-tools 命令行参数集成测试\n");
    printf("=====================================\n\n");

    /* 检查二进制文件是否存在 */
    if (access("bin/nfc-mfgen2", X_OK) != 0) {
        printf("警告: bin/nfc-mfgen2 不存在，尝试编译...\n");
        system("make");
    }

    printf(">>> 测试 nfc-mfgen2\n");
    RUN_TEST("no_args", test_nfc_mfgen2_no_args);
    RUN_TEST("--help", test_nfc_mfgen2_help);
    RUN_TEST("invalid_mode", test_nfc_mfgen2_invalid_mode);
    RUN_TEST("missing_file", test_nfc_mfgen2_missing_file);
    RUN_TEST("too_few_args", test_nfc_mfgen2_too_few_args);

    printf("\n>>> 测试 gen2-data\n");
    RUN_TEST("no_args", test_gen2_data_no_args);
    RUN_TEST("help_output", test_gen2_data_help_output);
    RUN_TEST("one_arg", test_gen2_data_one_arg);

    printf("\n>>> 测试 gen2-block0\n");
    RUN_TEST("no_args", test_gen2_block0_no_args);
    RUN_TEST("missing_file", test_gen2_block0_missing_file);
    RUN_TEST("help_output", test_gen2_block0_help_output);

    printf("\n=====================================\n");
    printf("  测试汇总\n");
    printf("=====================================\n");
    printf("  总计: %d\n", total_tests);
    printf("  通过: %d\n", passed_tests);
    printf("  失败: %d\n", failed_tests);
    printf("=====================================\n");

    /* 恢复原目录 */
    if (original_dir) {
        chdir(original_dir);
        free(original_dir);
    }

    return failed_tests > 0 ? 1 : 0;
}
