/* 
 * Mach Operating System
 * Copyright (c) 1993-1989 Carnegie Mellon University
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
 * 26-Feb-94  Johannes Helander (jvh) at Helsinki University of Technology
 *	Added mach_put_reply_port. mig_dealloc_reply_port now takes the
 *	port as an argument.
 *
 * $Log:	mig_support.c,v $
 * Revision 2.6  93/01/24  14:24:34  danner
 * 	Corrected include of mach/mach.h to mach.h.
 * 	[93/01/16            mrt]
 * 
 * Revision 2.5  93/01/14  18:03:49  danner
 * 	Changed the argument to mig_init to void * for compatibility
 * 	with the C-Threads mig_init.
 * 	[92/12/18            pds]
 * 	Converted file to ANSI C.
 * 	[92/12/11            pds]
 * 
 * Revision 2.2  90/06/02  15:12:42  rpd
 * 	Converted to new IPC.
 * 	[90/03/26  23:27:00  rpd]
 * 
 * Revision 2.1  89/08/03  17:05:48  rwd
 * Created.
 * 
 * 31-Aug-88  David Golub (dbg) at Carnegie-Mellon University
 *	Standalone version - no stdio assumed.
 *
 *
 *  12-May-88	Mary Thompson (mrt) at Carnegie Mellon
 *	included mach_error.h to remove lint
 *  30-Jul-87	Mary Thompson (mrt) at Carnegie Mellon
 *	started
 */
/*
 *  Abstract:
 *	Routines to set and deallocate the mig reply port.
 *	They are called from mig generated interfaces.
 *
 */

#ifdef AMD64_USER_LIBMACH
#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach_init.h>
#undef mach_task_self
#include "amd64/tcb.h"
#else
#include <mach.h>
#endif
#include <mach/mig_support.h>

static mach_port_t	mig_reply_port = MACH_PORT_NULL;
#ifdef AMD64_USER_LIBMACH
/* As in the original C Threads MIG support: transfer the startup reply
 * port to the initial thread, then use a private slot for each thread. */
static boolean_t threaded;
static unsigned int startup_cleanup;

void mach_mig_enable_threaded(void)
{
    if (threaded) return;
    mach_tcb_current()->reply_port = mig_reply_port;
    mig_reply_port = MACH_PORT_NULL;
    threaded = TRUE;
}

static mach_port_t *reply_slot(void)
{
    return threaded ? &mach_tcb_current()->reply_port : &mig_reply_port;
}
#endif

/*****************************************************
 *  Called by mach_init. This is necessary after
 *  a fork to get rid of bogus port number.
 ****************************************************/

void mig_init(void *first)
{
	if (first == (void *) MACH_PORT_NULL) {
#ifdef AMD64_USER_LIBMACH
        /* CRT calls this before FS is installed. Never disable live TLS. */
        if (threaded) return;
#endif
        mig_reply_port = MACH_PORT_NULL;
    }
}

/********************************************************
 *  Called by mig interfaces whenever they  need a reply port.
 *  Used to provide the same interface as multi-threaded tasks need.
 ********************************************************/

mach_port_t
mig_get_reply_port(void)
{
#ifdef AMD64_USER_LIBMACH
    mach_port_t *slot = reply_slot();
    if (*slot == MACH_PORT_NULL) *slot = mach_reply_port();
    return *slot;
#else
    if (mig_reply_port == MACH_PORT_NULL)
        mig_reply_port = mach_reply_port();
    return mig_reply_port;
#endif
}

/*************************************************************
 *  Called by mig interfaces after a timeout on the port.
 *  Could be called by user.
 ***********************************************************/

/*ARGSUSED*/
void
mig_dealloc_reply_port(mach_port_t p)
{
#ifdef AMD64_USER_LIBMACH
    mach_port_t *slot = reply_slot();
    unsigned int *cleanup = threaded ? &mach_tcb_current()->reply_cleanup : &startup_cleanup;
    if (!MACH_PORT_VALID(p) || *slot != p) return;
    *slot = MACH_PORT_NULL;
    /* The cleanup RPC needs a fresh reply port. Bound recursion if that
     * RPC also fails; never destroy a port owned by another thread. */
    if (*cleanup) return;
    *cleanup = 1;
    mach_port_t task = mach_task_self_;
    boolean_t temporary = !MACH_PORT_VALID(task);
    if (temporary) task = mach_task_self();
    if (MACH_PORT_VALID(task)) {
        (void)mach_port_mod_refs(task, p, MACH_PORT_RIGHT_RECEIVE, -1);
        if (temporary) (void)mach_port_deallocate(task, task);
    }
    *cleanup = 0;
#else
    mach_port_t port;

    port = mig_reply_port;
	mig_reply_port = MACH_PORT_NULL;

	(void) mach_port_mod_refs(mach_task_self(), port,
				  MACH_PORT_RIGHT_RECEIVE, -1);
#endif
}

/*************************************************************
 *  Called by mig interfaces when done with a port.
 *  Used to provide the same interface as needed when a custom
 *  allocator is used.
 ***********************************************************/

/*ARGSUSED*/
void
mig_put_reply_port(mach_port_t port)
{
	/* Do nothing */
}
