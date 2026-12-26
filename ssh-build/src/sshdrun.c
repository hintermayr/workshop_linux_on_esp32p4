/* sshdrun.c -- winziger SSH-Super-Server fuer NoMMU-Linux.
 * Lauscht auf TCP/22, nimmt Verbindungen an und startet pro Verbindung
 * "dropbear -i" (inetd-Modus) mit dem Socket als stdin/stdout/stderr --
 * via vfork()+exec, dem einzigen NoMMU-tauglichen Weg (kein fork()).
 * Das Kind ruft nur Syscalls + exec (keine malloc-Pfade), wie BusyBox es tut.
 */
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>

int main(void) {
    signal(SIGCHLD, SIG_IGN);   /* keine Zombies */
    signal(SIGPIPE, SIG_IGN);

    int s = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a; memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_port = htons(22); a.sin_addr.s_addr = INADDR_ANY;
    if (bind(s, (struct sockaddr *)&a, sizeof a) < 0) { perror("bind"); return 1; }
    listen(s, 4);

    for (;;) {
        int c = accept(s, 0, 0);
        if (c < 0) continue;
        pid_t p = vfork();
        if (p == 0) {                 /* Kind: nur Syscalls + exec */
            int k = open("/dev/kmsg", O_WRONLY);   /* dropbear -E: Fehler ins Kernel-Log */
            dup2(c, 0); dup2(c, 1);
            if (k >= 0) { dup2(k, 2); if (k > 2) close(k); } else dup2(c, 2);
            if (c > 2) close(c);
            close(s);
            execl("/usr/sbin/dropbear", "dropbear", "-i",
                  "-r", "/etc/dropbear/dropbear_ed25519_host_key", (char *)0);
            _exit(127);               /* exec fehlgeschlagen */
        }
        close(c);                     /* Eltern: eigene Kopie schliessen */
    }
    return 0;
}
