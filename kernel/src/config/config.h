/* 
 * Mach Operating System
 * Copyright (c) 1993-1987 Carnegie Mellon University
 * Copyright (c) 1991 IBM Corporation 
 * All Rights Reserved.
 * 
 * Permission to use, copy, modify and distribute this software and its
 * documentation is hereby granted, provided that both the copyright
 * notice and this permission notice appear in all copies of the
 * software, derivative works or modified versions, and any portions
 * thereof, and that both notices appear in supporting documentation,
 * and that the name IBM not be used in advertising or publicity 
 * pertaining to distribution of the software without specific, written
 * prior permission.
 * 
 * CARNEGIE MELLON AND IBM ALLOW FREE USE OF THIS SOFTWARE IN ITS "AS IS"
 * CONDITION.  CARNEGIE MELLON AND IBM DISCLAIM ANY LIABILITY OF ANY KIND FOR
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
 * $Log:	config.h,v $
 * Revision 2.14  93/05/10  17:47:59  rvb
 * 	Avoid type conflicts #ifdef __386BSD__.
 * 	[93/05/04  16:38:44  rvb]
 * 
 * Revision 2.13  93/03/11  13:47:50  danner
 * 	u_long -> u_int
 * 	[93/03/10            danner]
 * 
 * Revision 2.12  93/02/04  13:47:30  mrt
 * 	16-Jan-93 Mary Thompson (mrt) at Carnegie-Mellon University
 * 	Updated for switch from single source_directory to search_path.
 * 		Integrated PS2 code from IBM - from Prithvi
 * 	Removed CONFTYPE_ROMP,MMAX
 * 		Added d_init and d_intr to struct device for Sparc (sun4) - from Berman
 * 		Condensed history.
 * 
 * Revision 2.11  93/01/14  17:56:32  danner
 * 	Added alpha.
 * 	[92/12/01            af]
 * 
 * Revision 2.10  92/08/03  17:18:11  jfriedl
 * 	Added pc532.
 * 	[92/05/15            jvh]
 * 
 * Revision 2.9  92/01/24  18:15:45  rpd
 * 	Removed swap/dump/arg/root stuff.
 * 	[92/01/24            rpd]
 * 
 * Condensed history
 * 	Luna88k support.
 * 	cputypes.h->platforms.h
 * 	Added i860 support.
 * 	Merged CMU changes into Tahoe release.
 * 	Removed timezone, hadtz, dst, maxusers, maxdsiz, CONFIGDEP.
 * 	Added fopenp, get_VPATH, VPATH declarations.
 */

/*
 * Copyright (c) 1980 Regents of the University of California.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms are permitted
 * provided that the above copyright notice and this paragraph are
 * duplicated in all such forms and that any documentation,
 * advertising materials, and other materials related to such
 * distribution and use acknowledge that the software was developed
 * by the University of California, Berkeley.  The name of the
 * University may not be used to endorse or promote products derived
 * from this software without specific prior written permission.
 * THIS SOFTWARE IS PROVIDED ``AS IS'' AND WITHOUT ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, WITHOUT LIMITATION, THE IMPLIED
 * WARRANTIES OF MERCHANTIBILITY AND FITNESS FOR A PARTICULAR PURPOSE.
 *
 *	@(#)config.h	5.8 (Berkeley) 6/18/88
 */

/*
 * Config.
 */

#ifndef MACH_CONFIG_H
#define MACH_CONFIG_H

#include <stdio.h>
#include <sys/types.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

struct file_list {
	struct	file_list *f_next;	
	char	*f_fn;			/* the name */
	u_char	f_type;			/* see below */
	u_char	f_flags;		/* see below */
	short	f_special;		/* requires special make rule */
	char	*f_needs;
	char	*f_extra;		/* stuff to add to make line */
};

/*
 * Types.
 */
#define DRIVER		1
#define NORMAL		2
#define	INVISIBLE	3
#define	PROFILING	4
#define	SYSTEMSPEC	5

/*
 * Attributes (flags).
 */
#define	CONFIGDEP	0x01	/* obsolete? */
#define	OPTIONSDEF	0x02	/* options definition entry */
#define ORDERED		0x04	/* don't list in OBJ's, keep "files" order */
#define SEDIT		0x08	/* run sed filter (SQT) */

/*
 * Maximum number of fields for variable device fields (SQT).
 */
#define	NFIELDS		10

struct	idlst {
	char	*id;
	struct	idlst *id_next;
	int	id_vec;		/* Sun interrupt vector number */
#ifdef	luna88k
	short	id_span;		/* ISI: distance to next vector */
#endif /* luna88k */
};

struct device {
	int	d_type;			/* CONTROLLER, DEVICE, bus adaptor */
	struct	device *d_conn;		/* what it is connected to */
	char	*d_name;		/* name of device (e.g. rk11) */
	struct	idlst *d_vec;		/* interrupt vectors */
	int	d_pri;			/* interrupt priority */
	int	d_addr;			/* address of csr */
	int	d_unit;			/* unit number */
	int	d_drive;		/* drive number */
	int	d_slave;		/* slave number */
#define QUES	-1	/* -1 means '?' */
#define	UNKNOWN -2	/* -2 means not set yet */
	int	d_dk;			/* if init 1 set to number for iostat */
	int	d_flags;		/* nlags for device init */
	struct	device *d_next;		/* Next one in list */
        u_short d_mach;                 /* Sun - machine type (0 = all)*/
        u_short d_bus;                  /* Sun - bus type (0 = unknown) */
	u_int	d_fields[NFIELDS];	/* fields values (SQT) */
	int	d_bin;			/* interrupt bin (SQT) */
	int	d_addrmod;		/* address modifier (MIPS) */
        int     d_spl;                  /* spl number (I386) */
        int     d_mem_addr;             /* memory address (I386) */
        int     d_mem_length;           /* memory address length (I386) */
        int     d_ctlr;                 /* controller number (I386) */
	char	*d_init;		/* name of initialization routine (sun4) */
	char	*d_intr;		/* name of interrupt routine (sun4) */
};
#define TO_NEXUS	(struct device *)-1
#define TO_SLOT		(struct device *)-1

struct config {
	char	*c_dev;
	char	*s_sysname;
};

/*
 * Config has a global notion of which machine type it is
 * configuring for.  It uses the name of the target machine in choosing
 * files and directories.  Thus if the name of the machine is ``vax'',
 * it will build from ``vax/template.mk'' and use ``../vax/inline''
 * in the makerules, etc.
 */
int	conftype;
char	*conftypename;
#define	CONFTYPE_VAX	1
#define	CONFTYPE_SUN	2
#define	CONFTYPE_SUN2	4
#define	CONFTYPE_SUN3	5
#define	CONFTYPE_SQT	7
#define CONFTYPE_SUN4	8
#define	CONFTYPE_I386	9
#define	CONFTYPE_PS2	10
#define CONFTYPE_MIPSY	11
#define	CONFTYPE_MIPS	12
#define	CONFTYPE_I860	13
#define	CONFTYPE_MAC2	14
#define	CONFTYPE_SUN4C	15
#define	CONFTYPE_LUNA88K	16
#define CONFTYPE_PC532	17
#define CONFTYPE_ALPHA	18
#define CONFTYPE_AMD64	19

/*
 * For each machine, a set of CPU's may be specified as supported.
 * These and the options (below) are put in the C flags in the makefile.
 */
struct platform {
	char		 *name;
	struct	platform *next;
} *platform;

/*
 * In order to configure and build outside the kernel source tree,
 * we may wish to specify where the source tree lives.
 */

char *config_directory;
char *object_directory;


/*
 * A set of options may also be specified which are like CPU types,
 * but which may also specify values for the options.
 * A separate set of options may be defined for make-style options.
 */
struct opt {
	char	*op_name;
	char	*op_value;
	struct	opt *op_next;
}  *opt,
   *mkopt,
   *opt_tail,
   *mkopt_tail;

char	*ident;

int	do_trace;



#if	CONFTYPE_VAX
int	seen_mba, seen_uba;
#endif

int	seen_vme, seen_mbii;

struct	device *dtab;

char	errbuf[80];
int	yyline;

struct	file_list *ftab, *conf_list, **confp;
char	*PREFIX;

int	profiling;

#define eq(a,b)	(!strcmp(a,b))

#ifdef	mips
#define DEV_MASK 0xf
#define	DEV_SHIFT  4
#else /* mips */
#define DEV_MASK 0x7
#define	DEV_SHIFT  3
#endif /* mips */

/* Parser and lexer. */
int yyparse(void);
int yylex(void);
void yyerror(const char *s);
int kw_lookup(char *word);
int octal(char *str);
int hex(char *str);

/* Device configuration (gram.y). */
char *ns(char *str);
void newdev(struct device *dp);
void mkconf(char *sysname);
struct device *config_connect(char *dev, int num);
struct device *huhcon(char *dev);
void init_dev(struct device *dp);
void check_nexus(struct device *dev, int num);
void check_slot(struct device *dev, int num);
void bus_encode(u_int addr, struct device *dp);
struct device *find_scsibus(int num);

/* File and path utilities (main.c, mkmakefile.c). */
char *get_word(FILE *fp);
char *get_rest(FILE *fp);
char *path(char *file);
FILE *VPATHopen(char *file, char *mode);
char *tail(char *fn);
char *config_uppercase(char *str);

/* Makefile and platform header generation (mkmakefile.c). */
struct file_list *fl_lookup(char *file);
struct file_list *fltail_lookup(char *file);
struct file_list *new_fent(char *fn);
void makefile(void);
void read_files(void);
int opteq(char *cp, char *dp);
void put_source_file_name(FILE *fp, struct file_list *tp);
void do_objs(FILE *fp, char *msg, int ext);
void do_ordered(FILE *fp);
void do_files(FILE *fp, int ext);
void do_machdep(FILE *ofp);
void build_platforms(FILE *fp);
void do_build(char *name, void (*format)(FILE *));
void do_cflags(FILE *f);
void do_load(FILE *f);

/* Option and device-count headers (mkheaders.c). */
void headers(void);
void do_count(char *dev, char *hname, int search);
int file_needed(char *name);
void do_header(char *dev, char *hname, int count);
char *toheader(char *dev);
char *tomacro(char *dev);

/* Machine-specific I/O configuration (mkioconf.c). */
void vax_ioconf(void);
void sun_ioconf(void);
void sun4c_ioconf(void);
void dev_param(struct device *dp, char *str, long num);
void sqt_ioconf(void);
void ps2_ioconf(void);
int i386_bus(char *name);
void mips_ioconf(void);
char *intv2(struct device *dev);
char *concat3(char *buf, char *p1, char *p2, char *p3);
void declare(char *cp);
int is_declared(char *cp);
char *intv(struct device *dev);
char *qu(int num);
void empty_ioconf(void);

/* Interrupt glue generation (mkglue.c). */
void ubglue(void);
void dump_ubavec(FILE *fp, char *vector, int number);
void dump_std(FILE *fp, FILE *gp);
void dump_intname(FILE *fp, char *vector, int number);
void dump_ctrs(FILE *fp);
void dump_mb_handler(FILE *fp, struct idlst *vec, int number);
void mbglue(void);
void glue(FILE *fp, void (*dump_handler)(FILE *, struct idlst *, int));

#endif /* MACH_CONFIG_H */
