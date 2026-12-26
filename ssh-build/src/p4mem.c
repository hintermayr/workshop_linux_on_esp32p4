/* p4mem: read/write 32-bit words via /dev/mem.  p4mem ADDR [COUNT] | p4mem ADDR =VALUE */
#include <fcntl.h>
#include <unistd.h>
static unsigned long hexul(const char *s){unsigned long v=0;if(s[0]=='0'&&(s[1]=='x'||s[1]=='X'))s+=2;for(;*s;s++){char c=*s;v<<=4;if(c>='0'&&c<='9')v|=c-'0';else if(c>='a'&&c<='f')v|=c-'a'+10;else if(c>='A'&&c<='F')v|=c-'A'+10;}return v;}
static void puthex(char *p, unsigned long v){for(int i=7;i>=0;i--){p[i]="0123456789abcdef"[v&15];v>>=4;}}
int main(int argc, char **argv)
{
	if (argc < 2) return 2;
	unsigned long addr = hexul(argv[1]);
	int fd = open("/dev/mem", O_RDWR | O_SYNC);
	if (fd < 0) { write(2, "no /dev/mem\n", 12); return 1; }
	if (argc > 2 && argv[2][0] == '=') {
		unsigned int v = hexul(argv[2] + 1);
		return pwrite(fd, &v, 4, addr) == 4 ? 0 : 1;
	}
	int n = 1; if (argc > 2) { n = 0; for (const char *s = argv[2]; *s; s++) n = n * 10 + (*s - '0'); }
	char line[20]; line[8] = ':'; line[9] = ' '; line[18] = '\n';
	for (int i = 0; i < n; i++) {
		unsigned int v;
		if (pread(fd, &v, 4, addr + 4 * i) != 4) { write(2, "pread fail\n", 11); return 1; }
		puthex(line, addr + 4 * i); puthex(line + 10, v); write(1, line, 19);
	}
	return 0;
}
