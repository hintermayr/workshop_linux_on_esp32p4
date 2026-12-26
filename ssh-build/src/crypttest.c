/* crypttest -- verify the board's uClibc crypt() accepts the root password,
 * exactly as dropbear's password auth does: crypt(pw, stored_hash) == stored_hash.
 * This closes the last board-specific piece of SSH password login (the part that
 * was previously BROKEN with an MD5 $1$ hash the board's uClibc can't compute).
 * Logs PASS/FAIL to /dev/kmsg early in boot (reliable serial window). */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <crypt.h>

static void klog(const char *s) {
    int fd = open("/dev/kmsg", O_WRONLY);
    if (fd >= 0) { dprintf(fd, "crypttest: %s\n", s); close(fd); }
    printf("crypttest: %s\n", s);
}

int main(void) {
    /* read /etc/shadow, find the root: line, take field 2 (the hash) */
    int fd = open("/etc/shadow", O_RDONLY);
    if (fd < 0) { klog("cannot open /etc/shadow"); return 1; }
    char buf[4096]; ssize_t n = read(fd, buf, sizeof(buf)-1); close(fd);
    if (n <= 0) { klog("empty /etc/shadow"); return 1; }
    buf[n] = 0;

    char *line = strstr(buf, "root:");
    if (!line || (line != buf && line[-1] != '\n')) {
        /* ensure it is a line start */
        line = NULL;
        char *p = buf;
        while (p) {
            if (strncmp(p, "root:", 5) == 0) { line = p; break; }
            p = strchr(p, '\n'); if (p) p++;
        }
    }
    if (!line) { klog("no root: line"); return 1; }

    char *h = line + 5;                 /* start of field 2 (hash) */
    char *end = strchr(h, ':');
    if (!end) { klog("malformed root line"); return 1; }
    static char stored[512];
    size_t len = end - h;
    if (len >= sizeof(stored)) len = sizeof(stored)-1;
    memcpy(stored, h, len); stored[len] = 0;

    char algo[8] = "?";
    if (stored[0]=='$' && stored[2]=='$') { algo[0]='$'; algo[1]=stored[1]; algo[2]='$'; algo[3]=0; }

    char *got = crypt("mammut", stored);
    char msg[256];
    if (!got) { snprintf(msg,sizeof(msg),"crypt() returned NULL (algo %s unsupported by this libc!)",algo); klog(msg); return 2; }

    int ok = strcmp(got, stored) == 0;
    snprintf(msg, sizeof(msg), "pw='mammut' algo=%s -> %s (dropbear password auth will %s)",
             algo, ok?"MATCH":"NO-MATCH", ok?"ACCEPT":"REJECT");
    klog(msg);
    return ok ? 0 : 3;
}
