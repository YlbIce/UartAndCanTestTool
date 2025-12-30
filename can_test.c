#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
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

static volatile int keep_running = 1;

void signal_handler(int sig) {
    keep_running = 0;
}

/**
 * 设置CAN socket属性
 *
 * 该函数配置CAN socket，包括绑定到指定接口、设置过滤器等。
 *
 * @param fd       CAN socket的文件描述符
 * @param ifname   CAN接口名称（如can0）
 * @return         成功返回0，失败返回-1
 */
int set_can_attr(int fd, const char *ifname) {
    struct ifreq ifr;
    struct sockaddr_can addr;

    // 查找接口索引
    strcpy(ifr.ifr_name, ifname);
    if (ioctl(fd, SIOCGIFINDEX, &ifr) < 0) {
        perror("SIOCGIFINDEX");
        return -1;
    }

    // 绑定socket到CAN接口
    addr.can_family = AF_CAN;
    addr.can_ifindex = ifr.ifr_ifindex;

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        return -1;
    }

    // 设置过滤器：接收所有ID的消息
    struct can_filter rfilter;
    rfilter.can_id = 0;
    rfilter.can_mask = 0;
    setsockopt(fd, SOL_CAN_RAW, CAN_RAW_FILTER, &rfilter, sizeof(rfilter));

    return 0;
}

void usage(const char *prog) {
    fprintf(stderr, "Usage: %s -d <device> -m <mode> [-i <id>] [-l <loop_time>]\n", prog);
    fprintf(stderr, "  -d: CAN device (e.g., can0)\n");
    fprintf(stderr, "  -m: mode (0 = receive, 1 = send loop)\n");
    fprintf(stderr, "  -i: CAN ID for sending (default: 0x123)\n");
    fprintf(stderr, "  -l: loop interval in ms for sending (default: 100)\n");
    exit(EXIT_FAILURE);
}

int main(int argc, char *argv[]) {
    const char *device = NULL;
    int mode = -1;
    int can_id = 0x123;
    int loop_time = 100;
    int opt;

    while ((opt = getopt(argc, argv, "d:m:i:l:")) != -1) {
        switch (opt) {
            case 'd':
                device = optarg;
                break;
            case 'm':
                mode = atoi(optarg);
                break;
            case 'i':
                can_id = strtol(optarg, NULL, 0);
                break;
            case 'l':
                loop_time = atoi(optarg);
                break;
            default:
                usage(argv[0]);
        }
    }

    if (!device || mode < 0 || mode > 1) {
        usage(argv[0]);
    }

    // 创建CAN socket
    int fd = socket(PF_CAN, SOCK_RAW, CAN_RAW);
    if (fd < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    if (set_can_attr(fd, device) != 0) {
        close(fd);
        exit(EXIT_FAILURE);
    }

    // 注册信号处理，用于优雅退出
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    if (mode == 1) {
        // 循环发送模式
        struct can_frame frame;
        frame.can_id = can_id;
        frame.can_dlc = 8;
        uint8_t counter = 0;

        // 初始化数据
        int i;
        for (i = 0; i < 8; i++) {
            frame.data[i] = i + 1;
        }

        while (keep_running) {
            // 更新计数器
            frame.data[7] = counter++;
            frame.data[0] = counter;

            printf("%s SEND loop started: ID=0x%03X DLC=%d Data:",
                   device, frame.can_id, frame.can_dlc);
            for (i = 0; i < frame.can_dlc; i++) {
                printf(" %02X", frame.data[i]);
            }
            printf("\n");

            ssize_t sent = write(fd, &frame, sizeof(struct can_frame));
            if (sent < 0) {
                perror("write");
                break;
            }
            // 发送间隔
            usleep(loop_time * 1000);
        }
        printf("\n%s SEND loop stopped.\n", device);
    } else if (mode == 0) {
        // 接收模式
        struct can_frame frame;
        fd_set readfds;
        struct timeval timeout;

        printf("Listening on %s...\n", device);
        while (keep_running) {
            FD_ZERO(&readfds);
            FD_SET(fd, &readfds);
            timeout.tv_sec = 1;
            timeout.tv_usec = 0;

            int activity = select(fd + 1, &readfds, NULL, NULL, &timeout);
            if (activity < 0) {
                if (errno == EINTR) continue; // 被信号中断，继续
                perror("select");
                break;
            } else if (activity == 0) {
                continue;
            }

            if (FD_ISSET(fd, &readfds)) {
                ssize_t n = read(fd, &frame, sizeof(struct can_frame));
                if (n > 0) {
                    int i;
                    printf("%s RECV[%zd]: ID=0x%03X DLC=%d Data:",
                           device, n, frame.can_id, frame.can_dlc);
                    for (i = 0; i < frame.can_dlc; i++) {
                        printf(" %02X", frame.data[i]);
                    }
                    printf("\n");
                }
            }
        }
        printf("%s Receive loop stopped.\n", device);
    }

    close(fd);
    return 0;
}