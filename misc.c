#include <misc.h>

uint64_t file_save(const char * filename, void * buf, uint64_t len)
{
	FILE * out;
	int r;

	if(strcmp(filename, "-") == 0)
		out = stdout;
	else
		out = fopen(filename, "wb");
	if(!out)
	{
		perror("Failed to open output file");
		exit(-1);
	}
	r = fwrite(buf, len, 1, out);
	if(out != stdout)
		fclose(out);
	return r;
}

void * file_load(const char * filename, uint64_t * len)
{
	uint64_t offset = 0, bufsize = 8192;
	char * buf = malloc(bufsize);
	FILE * in;
	if(strcmp(filename, "-") == 0)
		in = stdin;
	else
		in = fopen(filename, "rb");
	if(!in)
	{
		perror("Failed to open input file");
		exit(-1);
	}
	while(1)
	{
		uint64_t len = bufsize - offset;
		uint64_t n = fread(buf + offset, 1, len, in);
		offset += n;
		if(n < len)
			break;
		bufsize *= 2;
		buf = realloc(buf, bufsize);
		if(!buf)
		{
			perror("Failed to resize load_file() buffer");
			exit(-1);
		}
	}
	if(len)
		*len = offset;
	if(in != stdin)
		fclose(in);
	return buf;
}

static inline unsigned char hex_to_bin(char c)
{
	if((c >= 'a') && (c <= 'f'))
		return c - 'a' + 10;
	if((c >= '0') && (c <= '9'))
		return c - '0';
	if((c >= 'A') && (c <= 'F'))
		return c - 'A' + 10;
	return 0;
}

unsigned char hex_string(const char * s, int o)
{
	return (hex_to_bin(s[o]) << 4) | hex_to_bin(s[o + 1]);
}

uint64_t strtosize(const char * s)
{
	const uint64_t k = 1024ULL;
	const uint64_t m = k * k;
	const uint64_t g = k * k * k;
	const uint64_t t = k * k * k * k;
	const uint64_t p = k * k * k * k * k;
	const uint64_t e = k * k * k * k * k * k;
	const uint64_t kb = 1000ULL;
	const uint64_t mb = 1000ULL * 1000;
	const uint64_t gb = 1000ULL * 1000 * 1000;
	const uint64_t tb = 1000ULL * 1000 * 1000 * 1000;
	const uint64_t pb = 1000ULL * 1000 * 1000 * 1000 * 1000;
	const uint64_t eb = 1000ULL * 1000 * 1000 * 1000 * 1000 * 1000;
	char * end;
	uint64_t n, mult;

	if(!s || !*s)
		goto err;
	{
		const char * p = s;
		while(isspace((unsigned char)*p))
			p++;
		if((*p == '-') || (*p == '+'))
			goto err;
	}
	errno = 0;
	n = strtoull(s, &end, 0);
	if(errno || (end == s))
		goto err;
	mult = 1;
	if(*end != '\0')
	{
		if((end[1] == 'B') && (end[2] == '\0'))
		{
			switch(end[0])
			{
			case 'k': mult = kb; break;
			case 'M': mult = mb; break;
			case 'G': mult = gb; break;
			case 'T': mult = tb; break;
			case 'P': mult = pb; break;
			case 'E': mult = eb; break;
			default: goto err;
			}
		}
		else if(end[1] == '\0')
		{
			switch(end[0])
			{
			case 'c': mult = 1; break;
			case 'w': mult = 2; break;
			case 'b': mult = 512; break;
			case 'K': mult = k; break;
			case 'M': mult = m; break;
			case 'G': mult = g; break;
			case 'T': mult = t; break;
			case 'P': mult = p; break;
			case 'E': mult = e; break;
			default: goto err;
			}
		}
		else
			goto err;
	}
	if((mult > 1) && (n > (UINT64_MAX / mult)))
		goto err;
	return n * mult;

err:
	fprintf(stderr, "xfel: invalid size '%s'\r\n", s ? s : "(null)");
	exit(1);
}

void hexdump(uint32_t addr, void * buf, size_t len)
{
	unsigned char * p = buf;
	size_t i, j;

	for(j = 0; j < len; j += 16)
	{
		printf("%08x: ", (uint32_t)(addr + j));
		for(i = 0; i < 16; i++)
		{
			if(j + i < len)
				printf("%02x ", p[j + i]);
			else
				printf("   ");
		}
		putchar(' ');
		for(i = 0; i < 16; i++)
		{
			if(j + i >= len)
				putchar(' ');
			else
				putchar(isprint(p[j + i]) ? p[j + i] : '.');
		}
		printf("\r\n");
	}
}
