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
 * $Log:	sprintf.c,v $
 * Revision 2.2  92/02/20  15:57:57  elf
 * 	Created.
 * 	[92/02/11            rpd]
 * 
 */

#ifdef AMD64_USER_LIBMACH
#include "mach_sa.h"
#include "sa_internal.h"
#include <stdint.h>
struct string_sink { char *buf; size_t size, used; };
static int savechar(void *arg, char c)
{
    struct string_sink *s = arg;
    if (s->size && s->used < s->size - 1) s->buf[s->used++] = c;
    return 0;
}
int vsnprintf(char *s, size_t size, const char *fmt, va_list ap)
{
    if (!s && size) return -1;
    struct string_sink sink = {s, size, 0};
    va_list copy;
    va_copy(copy, ap);
    int n = _doprnt(fmt, copy, savechar, &sink);
    va_end(copy);
    if (size) s[sink.used] = 0;
    return n;
}
int snprintf(char *s, size_t size, const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(s, size, fmt, ap); va_end(ap); return n;
}
int vsprintf(char *s, const char *fmt, va_list ap) { return vsnprintf(s, SIZE_MAX, fmt, ap); }
int sprintf(char *s, const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    int n = vsprintf(s, fmt, ap); va_end(ap); return n;
}

#else /* historical standalone implementation */
#include <varargs.h>

static void
savechar(arg, c)
	char *arg;
	int c;
{
	*(*(char **)arg)++ = c;
}

vsprintf(s, fmt, args)
	char *s;
	char *fmt;
	va_list args;
{
	_doprnt(fmt, args, 0, (void (*)()) savechar, (char *) &s);
	*s = 0;
}

/*VARARGS2*/
sprintf(s, fmt, va_alist)
	char *s;
	char *fmt;
	va_dcl
{
	va_list	args;

	va_start(args);
	vsprintf(s, fmt, args);
	va_end(args);
}

#endif /* AMD64_USER_LIBMACH */
