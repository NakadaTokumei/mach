/* 
 * Mach Operating System
 * Copyright (c) 1991,1990,1989 Carnegie Mellon University
 * All Rights Reserved.
 * 
 * Permission to use, copy, modify and distribute this software and its
 * documentation is hereby granted, provided that both the copyright
 * notice and this permission notice appear in all copies of the
 * software, derivative works or modified versions, and any portions
 * thereof, and that both notices appear in supporting documentation.
 * 
 * CARNEGIE MELLON ALLOWS FREE USE OF THIS SOFTWARE IN ITS "AS IS"
 * CONDITION.  CARNEGIE MELLON DISCLAIMS ANY LIABILITY OF ANY KIND FOR
 * ANY DAMAGES WHATSOEVER RESULTING FROM THE USE OF THIS SOFTWARE.
 * 
 * Carnegie Mellon requests users of this software to return to
 * 
 *  Software Distribution Coordinator  or  Software.Distribution@CS.CMU.EDU
 *  School of Computer Science
 *  Carnegie Mellon University
 *  Pittsburgh PA 15213-3890
 * 
 * any improvements or extensions that they make and grant Carnegie Mellon
 * the rights to redistribute these changes.
 */
/*
 * HISTORY
 * $Log:	doprnt.c,v $
 * Revision 2.3  93/01/14  18:02:59  danner
 * 	64bit cleanup.
 * 	[92/12/01            af]
 * 
 * Revision 2.2  92/02/20  15:58:00  elf
 * 	Moved from bootstrap to libmach.
 * 	[92/02/11            rpd]
 * 
 * Revision 2.2  92/01/03  19:55:21  dbg
 * 	Moved outside of kernel to bootstrap.
 * 	[91/08/02            dbg]
 * 
 * Revision 2.8  91/05/14  15:20:47  mrt
 * 	Correcting copyright
 * 
 * Revision 2.7  91/03/13  16:50:19  rpd
 * 	Should initialize the "count" before a device_read_inband().
 * 	Bug found by laverne@sumitomo.com.
 * 	[91/03/13  15:03:15  af]
 * 
 * Revision 2.6  91/02/05  17:00:25  mrt
 * 	Changed to new copyright
 * 	[91/01/28  14:54:14  mrt]
 * 
 * Revision 2.5  90/10/25  14:41:34  rwd
 * 	Modified boot_gets to allocate arrays from heap, not stack.
 * 	[90/10/23            rpd]
 * 
 * Revision 2.4  90/08/27  21:44:20  dbg
 * 	Pass extra argument to _doprnt.
 * 	[90/08/21            dbg]
 * 
 * Revision 2.3  90/06/02  14:45:13  rpd
 * 	Converted to new IPC and new host port mechanism.
 * 	[90/03/26  21:28:27  rpd]
 * 
 * Revision 2.2  90/01/11  11:40:53  dbg
 * 	Created.
 * 	[89/12/20            dbg]
 * 
 */

#ifdef AMD64_USER_LIBMACH
/* LP64 callback formatter, derived from the historical _doprnt.
 * Original formatter by Steve Summit, 3/25/87. Permission is granted to
 * use, modify, or propagate this code as long as this notice is incorporated.
 */
#include "mach_sa.h"
#include "sa_internal.h"
#include <limits.h>
#include <stdint.h>

struct output { sa_putc_t put; void *arg; int count; int failed; };
static void emit(struct output *o, char c)
{
    if (o->failed) return;
    if (o->count == INT_MAX || o->put(o->arg, c)) o->failed = 1;
    else ++o->count;
}
static void pad(struct output *o, char c, int n)
{
    while (n-- > 0 && !o->failed) emit(o, c);
}
static int decimal(const char **p)
{
    int n = 0;
    while (**p >= '0' && **p <= '9') {
        int d = *(*p)++ - '0';
        if (n > (INT_MAX - d) / 10) return -1;
        n = n * 10 + d;
    }
    return n;
}

/* Historical Mach %b register decoder: base byte, then bit or field
 * descriptors with printable labels. Bit numbers are one-based (1..32). */
static void bit_number(struct output *o, unsigned long long u, unsigned base)
{
    char buf[64]; unsigned n = 0;
    do { buf[n++] = "0123456789abcdef"[u % base]; u /= base; } while (u);
    while (n && !o->failed) emit(o, buf[--n]);
}
static int format_bits(struct output *o, unsigned long long u, const char *desc)
{
    const unsigned char *p = (const unsigned char *)desc;
    if (!p || *p < 2 || *p > 16) return -1;
    unsigned base = *p++;
    bit_number(o, u, base);
    int any = 0;
    while (*p && u && !o->failed) {
        unsigned hi = *p++, lo = hi;
        if (hi > 32) return -1;
        int field = *p && *p <= 32;
        if (field) { lo = *p++; if (lo > hi) return -1; }
        const unsigned char *name = p;
        while (*p > 32) ++p;
        if (name == p) return -1;
        unsigned long long value = (u >> (lo - 1)) & ((1ULL << (hi - lo + 1)) - 1);
        if (field || value) {
            emit(o, any ? ',' : '<'); any = 1;
            while (name < p) emit(o, (char)*name++);
            if (field) bit_number(o, value, base);
        }
    }
    if (any) emit(o, '>');
    return o->failed ? -1 : 0;
}

/* Integer-only formatting. Unsupported conversions return -1 instead of
 * consuming a va_arg of the wrong type. The sink owns buffering. */
int _doprnt(const char *fmt, va_list ap, sa_putc_t put, void *arg)
{
    struct output o = { put, arg, 0, 0 };
    for (; *fmt && !o.failed; ++fmt) {
        if (*fmt != '%') { emit(&o, *fmt); continue; }
        ++fmt;
        int left = 0, zero = 0, alt = 0, plus = 0, space = 0;
        for (;; ++fmt) {
            if (*fmt == '-') left = 1;
            else if (*fmt == '0') zero = 1;
            else if (*fmt == '#') alt = 1;
            else if (*fmt == '+') plus = 1;
            else if (*fmt == ' ') space = 1;
            else break;
        }
        int width = 0, prec = -1;
        if (*fmt == '*') {
            ++fmt; width = va_arg(ap, int);
            if (width == INT_MIN) return -1;
            if (width < 0) { width = -width; left = 1; }
        } else if ((width = decimal(&fmt)) < 0) return -1;
        if (*fmt == '.') {
            ++fmt;
            if (*fmt == '*') { ++fmt; prec = va_arg(ap, int); }
            else if ((prec = decimal(&fmt)) < 0) return -1;
        }
        enum { INT, LONG, LLONG, SIZE } len = INT;
        if (*fmt == 'l') { ++fmt; len = LONG; if (*fmt == 'l') { ++fmt; len = LLONG; } }
        else if (*fmt == 'z') { ++fmt; len = SIZE; }
        if (!*fmt) return -1;
        if (*fmt == '%' && len == INT) { emit(&o, '%'); continue; }
        if ((*fmt == 'c' || *fmt == 's') && len == INT) {
            char ch;
            const char *s;
            int n = 0;
            if (*fmt == 'c') { ch = (char)va_arg(ap, int); s = &ch; n = 1; }
            else {
                s = va_arg(ap, const char *); if (!s) s = "(null)";
                while ((prec < 0 || n < prec) && s[n]) { if (n == INT_MAX) return -1; ++n; }
            }
            if (!left) pad(&o, ' ', width - n);
            for (int i = 0; i < n && !o.failed; ++i) emit(&o, s[i]);
            if (left) pad(&o, ' ', width - n);
            continue;
        }
        if (*fmt == 'b' && (len == INT || len == LONG)) {
            unsigned long long bits = len == LONG ? va_arg(ap, unsigned long) : va_arg(ap, unsigned int);
            if (format_bits(&o, bits, va_arg(ap, const char *))) return -1;
            continue;
        }
        unsigned base = 10;
        unsigned long long u;
        char sign = 0;
        const char *digits = *fmt == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
        int pointer = *fmt == 'p';
        if (*fmt == 'd' || *fmt == 'i') {
            long long v;
            switch (len) {
            case LONG: v = va_arg(ap, long); break;
            case LLONG: v = va_arg(ap, long long); break;
            case SIZE: v = va_arg(ap, ptrdiff_t); break;
            default: v = va_arg(ap, int); break;
            }
            u = (unsigned long long)v;
            if (v < 0) { sign = '-'; u = 0ULL - u; }
            else sign = plus ? '+' : space ? ' ' : 0;
        } else if (pointer && len == INT) {
            u = (uintptr_t)va_arg(ap, void *); base = 16;
        } else if (*fmt == 'u' || *fmt == 'o' || *fmt == 'x' || *fmt == 'X') {
            base = *fmt == 'o' ? 8 : *fmt == 'u' ? 10 : 16;
            switch (len) {
            case LONG: u = va_arg(ap, unsigned long); break;
            case LLONG: u = va_arg(ap, unsigned long long); break;
            case SIZE: u = va_arg(ap, size_t); break;
            default: u = va_arg(ap, unsigned int); break;
            }
        } else return -1;
        const char *prefix = pointer || (alt && base == 16 && u) ? (*fmt == 'X' ? "0X" : "0x") : "";
        int pn = *prefix ? 2 : 0;
        char buf[sizeof(u)*8]; int n = 0;
        if (u || prec != 0 || pointer) do { buf[n++] = digits[u % base]; u /= base; } while (u);
        if (alt && base == 8 && (!n || buf[n-1] != '0') && prec <= n) prec = n + 1;
        int z = prec > n ? prec - n : 0;
        int overhead = n + pn + !!sign;
        if (z > INT_MAX - overhead) return -1;
        int fill = width > overhead + z ? width - overhead - z : 0;
        if (!left && (!zero || prec >= 0)) pad(&o, ' ', fill);
        if (sign) emit(&o, sign);
        for (int i = 0; i < pn; ++i) emit(&o, prefix[i]);
        if (!left && zero && prec < 0) pad(&o, '0', fill);
        pad(&o, '0', z);
        while (n && !o.failed) emit(&o, buf[--n]);
        if (left) pad(&o, ' ', fill);
    }
    return o.failed ? -1 : o.count;
}

#else /* historical standalone implementation */
#define EXPORT_BOOLEAN
#include <mach/boolean.h>
#include <varargs.h>

/*
 *  Common code for printf et al.
 *
 *  The calling routine typically takes a variable number of arguments,
 *  and passes the address of the first one.  This implementation
 *  assumes a straightforward, stack implementation, aligned to the
 *  machine's wordsize.  Increasing addresses are assumed to point to
 *  successive arguments (left-to-right), as is the case for a machine
 *  with a downward-growing stack with arguments pushed right-to-left.
 *
 *  To write, for example, fprintf() using this routine, the code
 *
 *	fprintf(fd, format, args)
 *	FILE *fd;
 *	char *format;
 *	{
 *	_doprnt(format, &args, fd);
 *	}
 *
 *  would suffice.  (This example does not handle the fprintf's "return
 *  value" correctly, but who looks at the return value of fprintf
 *  anyway?)
 *
 *  This version implements the following printf features:
 *
 *	%d	decimal conversion
 *	%u	unsigned conversion
 *	%x	hexadecimal conversion
 *	%X	hexadecimal conversion with capital letters
 *	%o	octal conversion
 *	%c	character
 *	%s	string
 *	%m.n	field width, precision
 *	%-m.n	left adjustment
 *	%0m.n	zero-padding
 *	%*.*	width and precision taken from arguments
 *
 *  This version does not implement %f, %e, or %g.  It accepts, but
 *  ignores, an `l' as in %ld, %lo, %lx, and %lu, and therefore will not
 *  work correctly on machines for which sizeof(long) != sizeof(int).
 *  It does not even parse %D, %O, or %U; you should be using %ld, %o and
 *  %lu if you mean long conversion.
 *
 *  As mentioned, this version does not return any reasonable value.
 *
 *  Permission is granted to use, modify, or propagate this code as
 *  long as this notice is incorporated.
 *
 *  Steve Summit 3/25/87
 */

/*
 * Added formats for decoding device registers:
 *
 * printf("reg = %b", regval, "<base><arg>*")
 *
 * where <base> is the output base expressed as a control character:
 * i.e. '\10' gives octal, '\20' gives hex.  Each <arg> is a sequence of
 * characters, the first of which gives the bit number to be inspected
 * (origin 1), and the rest (up to a control character (<= 32)) give the
 * name of the register.  Thus
 *	printf("reg = %b\n", 3, "\10\2BITTWO\1BITONE")
 * would produce
 *	reg = 3<BITTWO,BITONE>
 *
 * If the second character in <arg> is also a control character, it
 * indicates the last bit of a bit field.  In this case, printf will extract
 * bits <1> to <2> and print it.  Characters following the second control
 * character are printed before the bit field.
 *	printf("reg = %b\n", 0xb, "\10\4\3FIELD1=\2BITTWO\1BITONE")
 * would produce
 *	reg = b<FIELD1=2,BITONE>
 */
/*
 * Added for general use:
 *	#	prefix for alternate format:
 *		0x (0X) for hex
 *		leading 0 for octal
 *	+	print '+' if positive
 *	blank	print ' ' if positive
 *
 *	z	signed hexadecimal
 *	r	signed, 'radix'
 *	n	unsigned, 'radix'
 *
 *	D,U,O,Z	same as corresponding lower-case versions
 *		(compatibility)
 */

#define isdigit(d) ((d) >= '0' && (d) <= '9')
#define Ctod(c) ((c) - '0')

#define MAXBUF (sizeof(long int) * 8)		 /* enough for binary */

static
printnum(u, base, putc, putc_arg)
	register unsigned long	u;	/* number to print */
	register int		base;
	void			(*putc)();
	char			*putc_arg;
{
	char	buf[MAXBUF];	/* build number here */
	register char *	p = &buf[MAXBUF-1];
	static char digs[] = "0123456789abcdef";

	do {
	    *p-- = digs[u % base];
	    u /= base;
	} while (u != 0);

	while (++p != &buf[MAXBUF])
	    (*putc)(putc_arg, *p);
}

boolean_t	_doprnt_truncates = FALSE;

_doprnt(fmt, args, radix, putc, putc_arg)
	register char	*fmt;
	va_list		args;
	int		radix;		/* default radix - for '%r' */
 	void		(*putc)();	/* character output */
	char		*putc_arg;	/* argument for putc */
{
	int		length;
	int		prec;
	boolean_t	ladjust;
	char		padc;
	long		n;
	unsigned long	u;
	int		plus_sign;
	int		sign_char;
	boolean_t	altfmt, truncate;
	int		base;
	char		c;

	while (*fmt != '\0') {
	    if (*fmt != '%') {
		(*putc)(putc_arg, *fmt++);
		continue;
	    }

	    fmt++;

	    length = 0;
	    prec = -1;
	    ladjust = FALSE;
	    padc = ' ';
	    plus_sign = 0;
	    sign_char = 0;
	    altfmt = FALSE;

	    while (TRUE) {
		if (*fmt == '#') {
		    altfmt = TRUE;
		    fmt++;
		}
		else if (*fmt == '-') {
		    ladjust = TRUE;
		    fmt++;
		}
		else if (*fmt == '+') {
		    plus_sign = '+';
		    fmt++;
		}
		else if (*fmt == ' ') {
		    if (plus_sign == 0)
			plus_sign = ' ';
		    fmt++;
		}
		else
		    break;
	    }

	    if (*fmt == '0') {
		padc = '0';
		fmt++;
	    }

	    if (isdigit(*fmt)) {
		while(isdigit(*fmt))
		    length = 10 * length + Ctod(*fmt++);
	    }
	    else if (*fmt == '*') {
		length = va_arg(args, int);
		fmt++;
		if (length < 0) {
		    ladjust = !ladjust;
		    length = -length;
		}
	    }

	    if (*fmt == '.') {
		fmt++;
		if (isdigit(*fmt)) {
		    prec = 0;
		    while(isdigit(*fmt))
			prec = 10 * prec + Ctod(*fmt++);
		}
		else if (*fmt == '*') {
		    prec = va_arg(args, int);
		    fmt++;
		}
	    }

	    if (*fmt == 'l')
		fmt++;	/* need it if sizeof(int) < sizeof(long) */

	    truncate = FALSE;

	    switch(*fmt) {
		case 'b':
		case 'B':
		{
		    register char *p;
		    boolean_t	  any;
		    register int  i;

		    u = va_arg(args, unsigned long);
		    p = va_arg(args, char *);
		    base = *p++;
		    printnum(u, base, putc, putc_arg);

		    if (u == 0)
			break;

		    any = FALSE;
		    while (i = *p++) {
			/* NOTE: The '32' here is because ascii space */
			if (*p <= 32) {
			    /*
			     * Bit field
			     */
			    register int j;
			    if (any)
				(*putc)(putc_arg, ',');
			    else {
				(*putc)(putc_arg, '<');
				any = TRUE;
			    }
			    j = *p++;
			    for (; (c = *p) > 32; p++)
				(*putc)(putc_arg, c);
			    printnum((unsigned)( (u>>(j-1)) & ((2<<(i-j))-1)),
					base, putc, putc_arg);
			}
			else if (u & (1<<(i-1))) {
			    if (any)
				(*putc)(putc_arg, ',');
			    else {
				(*putc)(putc_arg, '<');
				any = TRUE;
			    }
			    for (; (c = *p) > 32; p++)
				(*putc)(putc_arg, c);
			}
			else {
			    for (; *p > 32; p++)
				continue;
			}
		    }
		    if (any)
			(*putc)(putc_arg, '>');
		    break;
		}

		case 'c':
		    c = va_arg(args, int);
		    (*putc)(putc_arg, c);
		    break;

		case 's':
		{
		    register char *p;
		    register char *p2;

		    if (prec == -1)
			prec = 0x7fffffff;	/* MAXINT */

		    p = va_arg(args, char *);

		    if (p == (char *)0)
			p = "";

		    if (length > 0 && !ladjust) {
			n = 0;
			p2 = p;

			for (; *p != '\0' && n < prec; p++)
			    n++;

			p = p2;

			while (n < length) {
			    (*putc)(putc_arg, ' ');
			    n++;
			}
		    }

		    n = 0;

		    while (*p != '\0') {
			if (++n > prec)
			    break;

			(*putc)(putc_arg, *p++);
		    }

		    if (n < length && ladjust) {
			while (n < length) {
			    (*putc)(putc_arg, ' ');
			    n++;
			}
		    }

		    break;
		}

		case 'o':
 		    truncate = _doprnt_truncates;
		case 'O':
		    base = 8;
		    goto print_unsigned;

		case 'd':
 		    truncate = _doprnt_truncates;
		case 'D':
		    base = 10;
		    goto print_signed;

		case 'u':
 		    truncate = _doprnt_truncates;
		case 'U':
		    base = 10;
		    goto print_unsigned;

		case 'x':
 		    truncate = _doprnt_truncates;
		case 'X':
		    base = 16;
		    goto print_unsigned;

		case 'z':
 		    truncate = _doprnt_truncates;
		case 'Z':
		    base = 16;
		    goto print_signed;

		case 'r':
 		    truncate = _doprnt_truncates;
		case 'R':
		    base = radix;
		    goto print_signed;

		case 'n':
 		    truncate = _doprnt_truncates;
		case 'N':
		    base = radix;
		    goto print_unsigned;

		print_signed:
		    n = va_arg(args, long);
		    if (n >= 0) {
			u = n;
			sign_char = plus_sign;
		    }
		    else {
			u = -n;
			sign_char = '-';
		    }
		    goto print_num;

		print_unsigned:
		    u = va_arg(args, unsigned long);
		    goto print_num;

		print_num:
		{
		    char	buf[MAXBUF];	/* build number here */
		    register char *	p = &buf[MAXBUF-1];
		    static char digits[] = "0123456789abcdef";
		    char *prefix = 0;

		    if (truncate) u = (long)((int)(u));

		    if (u != 0 && altfmt) {
			if (base == 8)
			    prefix = "0";
			else if (base == 16)
			    prefix = "0x";
		    }

		    do {
			*p-- = digits[u % base];
			u /= base;
		    } while (u != 0);

		    length -= (&buf[MAXBUF-1] - p);
		    if (sign_char)
			length--;
		    if (prefix)
			length -= strlen(prefix);

		    if (padc == ' ' && !ladjust) {
			/* blank padding goes before prefix */
			while (--length >= 0)
			    (*putc)(putc_arg, ' ');
		    }
		    if (sign_char)
			(*putc)(putc_arg, sign_char);
		    if (prefix)
			while (*prefix)
			    (*putc)(putc_arg, *prefix++);
		    if (padc == '0') {
			/* zero padding goes after sign and prefix */
			while (--length >= 0)
			    (*putc)(putc_arg, '0');
		    }
		    while (++p != &buf[MAXBUF])
			(*putc)(putc_arg, *p);

		    if (ladjust) {
			while (--length >= 0)
			    (*putc)(putc_arg, ' ');
		    }
		    break;
		}

		case '\0':
		    fmt--;
		    break;

		default:
		    (*putc)(putc_arg, *fmt);
	    }
	fmt++;
	}
}

#endif /* AMD64_USER_LIBMACH */
