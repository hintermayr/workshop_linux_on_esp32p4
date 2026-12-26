/* seedrng -- NoMMU ESP32-P4 crng kickstart + diagnosis.
 *
 * On this M-mode NoMMU board getrandom(2) with flags=0 can block forever
 * because the kernel crng never reaches "init done" (no HW RNG, no trusted
 * bootloader seed, and the jitter dance does not credit enough early).
 * dropbear/dropbearkey call seedrandom() -> blocking getrandom() -> they
 * hang before sending the SSH banner.
 *
 * This tool:
 *   1) reports the current crng state via a NON-blocking getrandom(),
 *   2) if not ready, harvests genuine timing jitter in userspace and feeds
 *      it into the kernel pool with RNDADDENTROPY (credited), which flips
 *      the crng to "init done" and unblocks every getrandom() afterwards,
 *   3) reports the state again.
 *
 * The jitter is real (inter-sample CLOCK_MONOTONIC deltas vary by cache,
 * pipeline and interrupt timing) but modest -- honest seed for an
 * educational board, not a substitute for a hardware RNG in production.
 *
 * All progress is written to /dev/kmsg so it shows on the serial console
 * early in boot, before the network wait.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <linux/random.h>

static void klog(const char *s) {
    int fd = open("/dev/kmsg", O_WRONLY);
    if (fd >= 0) { dprintf(fd, "seedrng: %s\n", s); close(fd); }
    printf("seedrng: %s\n", s);
}

static int entropy_avail(void) {
    int v = -1, fd = open("/proc/sys/kernel/random/entropy_avail", O_RDONLY);
    if (fd >= 0) { char b[32]={0}; if (read(fd, b, sizeof(b)-1) > 0) v = atoi(b); close(fd); }
    return v;
}

/* non-blocking crng probe: 0 = ready, 1 = not ready (EAGAIN), -1 = error */
static int crng_not_ready(void) {
    unsigned char tmp[16];
    long r = syscall(SYS_getrandom, tmp, sizeof(tmp), GRND_NONBLOCK);
    if (r == (long)sizeof(tmp)) return 0;
    if (r < 0 && errno == EAGAIN) return 1;
    if (r < 0 && errno == ENOSYS) return -2;
    return -1;
}

int main(void) {
    char msg[128];
    int before = entropy_avail();
    int nr = crng_not_ready();
    snprintf(msg, sizeof(msg), "start entropy_avail=%d crng=%s",
             before, nr==0?"READY":nr==1?"NOT-READY(EAGAIN)":nr==-2?"no-getrandom":"err");
    klog(msg);

    if (nr == 0) { klog("crng already ready, nothing to do"); return 0; }

    /* Harvest timing jitter. 4096 samples of CLOCK_MONOTONIC low bits,
     * folded into a 256-byte pool. A short, data-dependent spin between
     * samples amplifies scheduling/interrupt jitter. */
    enum { POOL = 256, SAMPLES = 4096 };
    struct {
        int entropy_count;   /* bits we claim */
        int buf_size;        /* bytes */
        unsigned char buf[POOL];
    } rpi;
    memset(&rpi, 0, sizeof(rpi));
    volatile unsigned long spin = 1;
    for (int i = 0; i < SAMPLES; i++) {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        unsigned long v = (unsigned long)ts.tv_nsec ^ ((unsigned long)ts.tv_sec << 7);
        rpi.buf[i % POOL] ^= (unsigned char)(v)        ;
        rpi.buf[(i*7+3) % POOL] ^= (unsigned char)(v >> 8);
        rpi.buf[(i*13+5) % POOL] ^= (unsigned char)(v >> 16);
        unsigned long reps = (v & 0x3f) + 1;
        for (unsigned long k = 0; k < reps; k++) spin = spin * 1103515245UL + 12345UL;
    }
    rpi.buf[0] ^= (unsigned char)spin;
    rpi.buf[1] ^= (unsigned char)getpid();

    /* Credit a conservative 256 bits -- enough to cross the crng init
     * threshold, well below the 2048 bits of data we actually mixed. */
    rpi.entropy_count = 256;
    rpi.buf_size = POOL;

    int fd = open("/dev/random", O_WRONLY);
    if (fd < 0) { klog("open /dev/random failed"); return 1; }
    if (ioctl(fd, RNDADDENTROPY, &rpi) < 0) {
        snprintf(msg, sizeof(msg), "RNDADDENTROPY failed: %s", strerror(errno));
        klog(msg); close(fd); return 1;
    }
    close(fd);

    int after = entropy_avail();
    nr = crng_not_ready();
    snprintf(msg, sizeof(msg), "after RNDADDENTROPY entropy_avail=%d crng=%s",
             after, nr==0?"READY":nr==1?"STILL-NOT-READY":"err");
    klog(msg);
    return nr == 0 ? 0 : 2;
}
