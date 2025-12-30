#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <termios.h>
#include <sys/select.h>
#include <signal.h>
#include <getopt.h>
#include <sys/types.h>

// 如果CRTSCTS未定义，则定义它
#ifndef CRTSCTS
#define CRTSCTS 020000000000
#endif

static volatile int keep_running = 1;

void signal_handler(int sig) {
    keep_running = 0;
}

/**
 * 设置串口属性
 * 
 * 该函数配置指定文件描述符的串口设备，包括波特率、数据位、停止位、校验等参数。
 * 配置为8位数据位、无校验、1个停止位、无流控制的异步收发模式。
 * 
 * @param fd       串口设备的文件描述符
 * @param baudrate 波特率设置
 * @return         成功返回0，失败返回-1
 */
int set_serial_attr(int fd, int baudrate) {
    struct termios tty;

    if (tcgetattr(fd, &tty) != 0) {
        perror("tcgetattr");
        return -1;
    }

    // 设置输出和输入波特率
    cfsetospeed(&tty, baudrate);
    cfsetispeed(&tty, baudrate);

    // 配置控制标志：无校验、1个停止位、8位数据位、禁用硬件流控、启用接收器和本地模式
    tty.c_cflag &= ~PARENB;
    tty.c_cflag &= ~CSTOPB;
    tty.c_cflag &= ~CSIZE;
    tty.c_cflag |= CS8;
    tty.c_cflag &= ~CRTSCTS;
    tty.c_cflag |= CREAD | CLOCAL;

    // 配置本地标志：原始模式（非规范模式）、禁用回显和信号处理
    tty.c_lflag &= ~ICANON;
    tty.c_lflag &= ~ECHO;
    tty.c_lflag &= ~ECHOE;
    tty.c_lflag &= ~ISIG;

    // 配置输入标志：禁用软件流控、忽略特殊字符处理
    tty.c_iflag &= ~(IXON | IXOFF | IXANY);
    tty.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL);

    // 配置输出标志：禁用输出处理
    tty.c_oflag &= ~OPOST;
    tty.c_oflag &= ~ONLCR;

    // 设置最小字符数和超时时间
    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 0;

    if (tcsetattr(fd, TCSANOW, &tty) != 0) {
        perror("tcsetattr");
        return -1;
    }

    return 0;
}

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
            fprintf(stderr, "Unsupported baud rate: %d\n", baud);
            exit(EXIT_FAILURE);
    }
}

void usage(const char *prog) {
    fprintf(stderr, "Usage: %s -d <device> -b <baudrate> -m <mode>\n", prog);
    fprintf(stderr, "  -d: serial device (e.g., /dev/ttyAS3)\n");
    fprintf(stderr, "  -b: baud rate (e.g., 115200)\n");
    fprintf(stderr, "  -m: mode (0 = receive, 1 = send loop)\n");
    exit(EXIT_FAILURE);
}

int main(int argc, char *argv[]) {
    const char *device = NULL;
    int baudrate = 0;
    int mode = -1;
    int opt;

    while ((opt = getopt(argc, argv, "d:b:m:")) != -1) {
        switch (opt) {
            case 'd':
                device = optarg;
                break;
            case 'b':
                baudrate = atoi(optarg);
                break;
            case 'm':
                mode = atoi(optarg);
                break;
            default:
                usage(argv[0]);
        }
    }

    if (!device || baudrate <= 0 || mode < 0 || mode > 1) {
        usage(argv[0]);
    }

    int fd = open(device, O_RDWR | O_NOCTTY | O_NDELAY);
    if (fd < 0) {
        perror("open serial device");
        exit(EXIT_FAILURE);
    }

    speed_t baud = get_baudrate(baudrate);
    if (set_serial_attr(fd, baud) != 0) {
        close(fd);
        exit(EXIT_FAILURE);
    }

    // 注册信号处理，用于优雅退出
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    if (mode == 1) {
        // 循环发送模式
        const char *msg = "1234567890";
        ssize_t len = strlen(msg);
		
        while (keep_running) {
			printf("%s SEND loop started: %s\n", device, msg);
            ssize_t sent = write(fd, msg, len);
            if (sent < 0) {
                perror("write");
                break;
            }
            // 可选：添加发送间隔，避免过快（例如 100ms）
            usleep(2000000); // 100ms，可根据需要调整或删除
        }
        printf("\n%s SEND loop stopped.\n", device);
    } else if (mode == 0) {
        // 接收模式（保持不变）
        char buffer[256];
        fd_set readfds;
        struct timeval timeout;

        printf("Listening on %s...\n", device);
        while (keep_running) {
            FD_ZERO(&readfds);
            FD_SET(fd, &readfds);
            timeout.tv_sec = 0;
            timeout.tv_usec = 200000;

            int activity = select(fd + 1, &readfds, NULL, NULL, &timeout);
            if (activity < 0) {
                if (errno == EINTR) continue; // 被信号中断，继续
                perror("select");
                break;
            } else if (activity == 0) {
                continue;
            }

            if (FD_ISSET(fd, &readfds)) {
                ssize_t n = read(fd, buffer, sizeof(buffer) - 1);
                if (n > 0) {
                    buffer[n] = '\0';
                    printf("%s RECV[%zd]：%s\n", device, n, buffer);
                }
            }
        }
        printf("%s Receive loop stopped.\n", device);
    }

    close(fd);
    return 0;
}