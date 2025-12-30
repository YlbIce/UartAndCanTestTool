#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <termios.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <signal.h>
#include <getopt.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <stdint.h>
#include <arpa/inet.h>

// 如果CRTSCTS未定义，则定义它
#ifndef CRTSCTS
#define CRTSCTS 020000000000
#endif

static volatile int keep_running = 1;

void signal_handler(int sig) {
    keep_running = 0;
}

// UART相关函数
speed_t get_baudrate(int baud) {
    switch (baud) {
        case 9600:   return B9600;
        case 19200:  return B19200;
        case 38400:  return B38400;
        case 57600:  return B57600;
        case 115200: return B115200;
        case 230400: return B230400;
        case 460800: return B460800;
        case 500000: return B500000;
        case 576000: return B576000;
        case 921600: return B921600;
        default:
            fprintf(stderr, "不支持的波特率: %d\n", baud);
            exit(EXIT_FAILURE);
    }
}

int set_serial_attr(int fd, int baudrate) {
    struct termios tty;

    if (tcgetattr(fd, &tty) != 0) {
        perror("tcgetattr");
        return -1;
    }

    cfsetospeed(&tty, baudrate);
    cfsetispeed(&tty, baudrate);

    tty.c_cflag &= ~PARENB;
    tty.c_cflag &= ~CSTOPB;
    tty.c_cflag &= ~CSIZE;
    tty.c_cflag |= CS8;
    tty.c_cflag &= ~CRTSCTS;
    tty.c_cflag |= CREAD | CLOCAL;

    tty.c_lflag &= ~ICANON;
    tty.c_lflag &= ~ECHO;
    tty.c_lflag &= ~ECHOE;
    tty.c_lflag &= ~ISIG;

    tty.c_iflag &= ~(IXON | IXOFF | IXANY);
    tty.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL);

    tty.c_oflag &= ~OPOST;
    tty.c_oflag &= ~ONLCR;

    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 0;

    if (tcsetattr(fd, TCSANOW, &tty) != 0) {
        perror("tcsetattr");
        return -1;
    }

    return 0;
}

// CAN相关函数
int set_can_attr(int fd, const char *ifname) {
    struct ifreq ifr;
    struct sockaddr_can addr;

    strcpy(ifr.ifr_name, ifname);
    if (ioctl(fd, SIOCGIFINDEX, &ifr) < 0) {
        perror("SIOCGIFINDEX");
        return -1;
    }

    addr.can_family = AF_CAN;
    addr.can_ifindex = ifr.ifr_ifindex;

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        return -1;
    }

    // 接收所有ID的消息
    struct can_filter rfilter;
    rfilter.can_id = 0;
    rfilter.can_mask = 0;
    setsockopt(fd, SOL_CAN_RAW, CAN_RAW_FILTER, &rfilter, sizeof(rfilter));

    return 0;
}

void usage(const char *prog) {
    fprintf(stderr, "\n通信接口测试工具\n");
    fprintf(stderr, "用法: %s [选项]\n\n", prog);
    fprintf(stderr, "通用选项:\n");
    fprintf(stderr, "  -t <type>     接口类型 (uart/can) [必需]\n");
    fprintf(stderr, "  -d <device>   设备名称 [必需]\n");
    fprintf(stderr, "  -m <mode>     工作模式 (0=接收, 1=发送) [必需]\n");
    fprintf(stderr, "  -i <timeout>  读取超时时间(毫秒) (默认:1000ms)\n");
    fprintf(stderr, "  -l <interval> 发送间隔时间(毫秒) (默认:100ms)\n");
    fprintf(stderr, "  -h            显示帮助信息\n\n");
    fprintf(stderr, "UART专用选项:\n");
    fprintf(stderr, "  -b <baudrate> 波特率 (默认:115200)\n\n");
    fprintf(stderr, "CAN专用选项:\n");
    fprintf(stderr, "  -c <canid>    CAN ID (十六进制, 默认:0x123)\n\n");
    fprintf(stderr, "示例:\n");
    fprintf(stderr, "  # UART接收模式\n");
    fprintf(stderr, "  %s -t uart -d /dev/ttyAS3 -m 0 -b 115200 -i 2000\n\n", prog);
    fprintf(stderr, "  # UART发送模式\n");
    fprintf(stderr, "  %s -t uart -d /dev/ttyAS3 -m 1 -b 115200 -l 1000\n\n", prog);
    fprintf(stderr, "  # CAN接收模式\n");
    fprintf(stderr, "  %s -t can -d can0 -m 0 -i 1000\n\n", prog);
    fprintf(stderr, "  # CAN发送模式\n");
    fprintf(stderr, "  %s -t can -d can0 -m 1 -c 0x456 -l 50\n\n", prog);
    exit(EXIT_FAILURE);
}

int uart_test(const char *device, int baudrate, int mode, int timeout_ms, int interval_ms) {
    int fd = open(device, O_RDWR | O_NOCTTY | O_NDELAY);
    if (fd < 0) {
        perror("打开串口设备失败");
        return -1;
    }

    speed_t baud = get_baudrate(baudrate);
    if (set_serial_attr(fd, baud) != 0) {
        close(fd);
        return -1;
    }

    printf("UART设备: %s, 波特率: %d\n", device, baudrate);
    printf("读取超时: %dms, 发送间隔: %dms\n\n", timeout_ms, interval_ms);

    if (mode == 1) {
        // UART发送模式
        const char *msg = "1234567890";
        ssize_t len = strlen(msg);
        uint32_t counter = 0;
        char send_buf[256];

        while (keep_running) {
            snprintf(send_buf, sizeof(send_buf), "[%u] %s", counter++, msg);
            printf("%s 发送[%u]: %s\n", device, counter, send_buf);

            ssize_t sent = write(fd, send_buf, strlen(send_buf));
            if (sent < 0) {
                perror("写入失败");
                break;
            }
            usleep(interval_ms * 1000);
        }
        printf("\n%s 发送循环已停止\n", device);
    } else {
        // UART接收模式
        char buffer[256];
        fd_set readfds;
        struct timeval timeout;

        printf("监听 %s...\n", device);
        while (keep_running) {
            FD_ZERO(&readfds);
            FD_SET(fd, &readfds);
            timeout.tv_sec = timeout_ms / 1000;
            timeout.tv_usec = (timeout_ms % 1000) * 1000;

            int activity = select(fd + 1, &readfds, NULL, NULL, &timeout);
            if (activity < 0) {
                if (errno == EINTR) continue;
                perror("select失败");
                break;
            } else if (activity == 0) {
                printf(".");
                fflush(stdout);
                continue;
            }

            if (FD_ISSET(fd, &readfds)) {
                ssize_t n = read(fd, buffer, sizeof(buffer) - 1);
                if (n > 0) {
                    buffer[n] = '\0';
                    printf("\n%s 接收[%zd]: %s", device, n, buffer);
                }
            }
        }
        printf("\n%s 接收循环已停止\n", device);
    }

    close(fd);
    return 0;
}

int can_test(const char *device, int mode, int can_id, int timeout_ms, int interval_ms) {
    int sock_cfg;
    struct ifreq ifr;

    // 创建socket用于配置网络接口
    sock_cfg = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock_cfg < 0) {
        perror("创建配置socket失败");
        return -1;
    }

    // 检查是否有root权限
    if (getuid() != 0) {
        printf("警告: 当前不是root用户，可能无法配置CAN接口\n");
        printf("尝试配置...\n\n");
    }

    // 1. 先关闭CAN接口
    printf("配置CAN接口: %s\n", device);
    printf("  1. 关闭CAN接口...\n");

    // 使用system命令执行ip link set down
    char cmd_down[256];
    snprintf(cmd_down, sizeof(cmd_down), "ip link set %s down 2>&1", device);
    int ret = system(cmd_down);
    if (ret != 0) {
        // 如果down失败，继续执行（可能接口本身已经down）
        printf("  警告: 无法关闭接口 %s (可能已经关闭或权限不足)\n", device);
    }

    // 2. 设置CAN接口参数并启动
    printf("  2. 配置CAN接口 (500000bps)...\n");
    char cmd_up[256];
    snprintf(cmd_up, sizeof(cmd_up), "ip link set %s type can bitrate 500000 2>&1", device);
    ret = system(cmd_up);
    if (ret != 0) {
        printf("  警告: 无法配置CAN接口 %s，继续尝试...\n", device);
    }

    printf("  3. 启动CAN接口...\n");
    snprintf(cmd_up, sizeof(cmd_up), "ip link set %s up 2>&1", device);
    ret = system(cmd_up);
    if (ret != 0) {
        printf("  警告: 无法启动CAN接口 %s\n", device);
        printf("  提示: 请确保有root权限或接口存在\n");
        // 不返回错误，继续尝试socket创建
    }

    // 等待接口稳定
    printf("  4. 等待接口稳定...\n");
    usleep(100000); // 100ms

    close(sock_cfg);
    printf("CAN接口配置完成\n\n");

    // 创建CAN socket用于通信
    int fd = socket(PF_CAN, SOCK_RAW, CAN_RAW);
    if (fd < 0) {
        perror("创建CAN socket失败");
        return -1;
    }

    if (set_can_attr(fd, device) != 0) {
        close(fd);
        return -1;
    }

    printf("CAN设备: %s, ID: 0x%03X\n", device, can_id);
    printf("读取超时: %dms, 发送间隔: %dms\n\n", timeout_ms, interval_ms);

    if (mode == 1) {
        // CAN发送模式
        struct can_frame frame;
        frame.can_id = can_id;
        frame.can_dlc = 8;
        uint8_t counter = 0;

        int i;
        for (i = 0; i < 8; i++) {
            frame.data[i] = i + 1;
        }

        while (keep_running) {
            frame.data[0] = counter;
            frame.data[7] = counter++;

            printf("%s 发送: ID=0x%03X DLC=%d 数据:",
                   device, frame.can_id, frame.can_dlc);
            for (i = 0; i < frame.can_dlc; i++) {
                printf(" %02X", frame.data[i]);
            }
            printf("\n");

            ssize_t sent = write(fd, &frame, sizeof(struct can_frame));
            if (sent < 0) {
                perror("写入失败");
                break;
            }
            usleep(interval_ms * 1000);
        }
        printf("\n%s 发送循环已停止\n", device);
    } else {
        // CAN接收模式
        struct can_frame frame;
        fd_set readfds;
        struct timeval timeout;

        printf("监听 %s...\n", device);
        while (keep_running) {
            FD_ZERO(&readfds);
            FD_SET(fd, &readfds);
            timeout.tv_sec = timeout_ms / 1000;
            timeout.tv_usec = (timeout_ms % 1000) * 1000;

            int activity = select(fd + 1, &readfds, NULL, NULL, &timeout);
            if (activity < 0) {
                if (errno == EINTR) continue;
                perror("select失败");
                break;
            } else if (activity == 0) {
                printf(".");
                fflush(stdout);
                continue;
            }

            if (FD_ISSET(fd, &readfds)) {
                ssize_t n = read(fd, &frame, sizeof(struct can_frame));
                if (n > 0) {
                    int i;
                    printf("\n%s 接收[%zd]: ID=0x%03X DLC=%d 数据:",
                           device, n, frame.can_id, frame.can_dlc);
                    for (i = 0; i < frame.can_dlc; i++) {
                        printf(" %02X", frame.data[i]);
                    }
                    printf("\n");
                }
            }
        }
        printf("\n%s 接收循环已停止\n", device);
    }

    close(fd);
    return 0;
}

int main(int argc, char *argv[]) {
    const char *device = NULL;
    const char *type = NULL;
    int mode = -1;
    int baudrate = 115200;
    int can_id = 0x123;
    int timeout_ms = 1000;
    int interval_ms = 100;
    int opt;

    while ((opt = getopt(argc, argv, "t:d:m:b:c:i:l:h")) != -1) {
        switch (opt) {
            case 't':  // 接口类型
                type = optarg;
                break;
            case 'd':  // 设备名称
                device = optarg;
                break;
            case 'm':  // 模式
                mode = atoi(optarg);
                break;
            case 'b':  // 波特率
                baudrate = atoi(optarg);
                break;
            case 'c':  // CAN ID
                can_id = strtol(optarg, NULL, 0);
                break;
            case 'i':  // 超时时间
                timeout_ms = atoi(optarg);
                break;
            case 'l':  // 发送间隔
                interval_ms = atoi(optarg);
                break;
            case 'h':  // 帮助
            default:
                usage(argv[0]);
        }
    }

    // 参数验证
    if (!type || !device || mode < 0 || mode > 1) {
        usage(argv[0]);
    }

    if (strcmp(type, "uart") != 0 && strcmp(type, "can") != 0) {
        fprintf(stderr, "错误: 接口类型必须是 'uart' 或 'can'\n");
        exit(EXIT_FAILURE);
    }

    if (timeout_ms < 0 || interval_ms < 0) {
        fprintf(stderr, "错误: 超时时间和间隔时间必须大于等于0\n");
        exit(EXIT_FAILURE);
    }

    // 注册信号处理
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    printf("\n=== 通信接口测试工具 ===\n");
    printf("接口类型: %s\n", type);
    printf("工作模式: %s\n", mode == 1 ? "发送" : "接收");

    int result = 0;
    if (strcmp(type, "uart") == 0) {
        result = uart_test(device, baudrate, mode, timeout_ms, interval_ms);
    } else if (strcmp(type, "can") == 0) {
        result = can_test(device, mode, can_id, timeout_ms, interval_ms);
    }

    if (result == 0) {
        printf("\n测试完成\n");
    } else {
        printf("\n测试失败\n");
        exit(EXIT_FAILURE);
    }

    return 0;
}