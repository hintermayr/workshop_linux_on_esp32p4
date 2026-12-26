/* sshprobe -- connect to 127.0.0.1:22, read the SSH banner, report to kmsg.
 * On-board end-to-end proof that dropbear sends its version banner (i.e. no
 * longer hangs in seedrandom()/getrandom() before the banner). Needs no host
 * network, so it is captured in the reliable early-boot serial window. */
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

static void klog(const char *s) {
    int fd = open("/dev/kmsg", O_WRONLY);
    if (fd >= 0) { dprintf(fd, "sshprobe: %s\n", s); close(fd); }
    printf("sshprobe: %s\n", s);
}

int main(void) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { klog("socket failed"); return 1; }
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(22);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); /* 127.0.0.1 */

    struct timeval tv = { .tv_sec = 8, .tv_usec = 0 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    if (connect(s, (struct sockaddr *)&a, sizeof(a)) < 0) {
        char m[96]; snprintf(m, sizeof(m), "connect 127.0.0.1:22 failed: %s", strerror(errno));
        klog(m); close(s); return 2;
    }
    char buf[128];
    ssize_t n = read(s, buf, sizeof(buf) - 1);
    if (n <= 0) {
        char m[96]; snprintf(m, sizeof(m), "connected but NO banner: %s", n==0?"eof":strerror(errno));
        klog(m); close(s); return 3;
    }
    buf[n] = 0;
    /* strip CR/LF for a clean one-line log */
    for (char *p = buf; *p; p++) if (*p=='\r'||*p=='\n') { *p = 0; break; }
    char m[160]; snprintf(m, sizeof(m), "BANNER OK (%zd bytes): %s", n, buf);
    klog(m);
    close(s);
    return 0;
}
