/* 
 * Mach Operating System
 * Copyright (c) 1991,1990 Carnegie Mellon University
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
 * $Log:	mach_msg_server.c,v $
 * Revision 2.8  93/03/09  10:58:57  danner
 * 	Added decl for extern malloc().
 * 	[93/02/12            af]
 * 
 * Revision 2.7  92/04/01  19:38:21  rpd
 * 	Added MIG_DESTROY_REQUEST.
 * 	[92/03/09            rpd]
 * 
 * Revision 2.6  92/01/27  16:43:28  rpd
 * 	Added MACH_SEND_TIMED_OUT case.
 * 	[92/01/26            rpd]
 * 
 * Revision 2.5  92/01/23  15:22:28  rpd
 * 	Fixed to handle MACH_RCV_TOO_LARGE from receives.
 * 	Fixed to supply MACH_SEND_TIMEOUT when necessary.
 * 	[92/01/20            rpd]
 * 
 * Revision 2.4  91/05/14  17:53:22  mrt
 * 	Correcting copyright
 * 
 * Revision 2.3  91/02/14  14:17:47  mrt
 * 	Added new Mach copyright
 * 	[91/02/13  12:44:20  mrt]
 * 
 * Revision 2.2  90/08/06  17:23:58  rpd
 * 	Created.
 * 
 */

#include <mach/boolean.h>
#include <mach/kern_return.h>
#include <mach/port.h>
#include <mach/message.h>
#include <mach/mig_errors.h>

#ifdef AMD64_USER_LIBMACH
#include <mach.h>
#include <mach/mig_support.h>

/* Freestanding version of the original server loop. A demux must follow
 * the MIG reply/ownership convention and fit its reply in max_size bytes.
 * Separate send and receive operations make the ownership transition
 * explicit, including a receive error after a successful send. */
mach_msg_return_t
mach_msg_server(boolean_t (*demux)(mach_msg_header_t *, mach_msg_header_t *),
                mach_msg_size_t max_size, mach_port_t rcv_name)
{
    vm_address_t request_addr = 0, reply_addr = 0;
    mig_reply_header_t *request, *reply;
    mach_msg_return_t mr;

    if (!demux || max_size < sizeof(mig_reply_header_t) ||
        !MACH_PORT_VALID(rcv_name))
        return KERN_INVALID_ARGUMENT;
    mr = mach_init();
    if (mr != KERN_SUCCESS)
        return mr;
    /* mach_msg_size_t is 32-bit; VM sizes are 64-bit on AMD64. */
    mig_allocate(&request_addr, max_size);
    if (!request_addr)
        return KERN_RESOURCE_SHORTAGE;
    mig_allocate(&reply_addr, max_size);
    if (!reply_addr) {
        mr = KERN_RESOURCE_SHORTAGE;
        goto out;
    }
    request = (mig_reply_header_t *)request_addr;
    reply = (mig_reply_header_t *)reply_addr;

    for (;;) {
        mr = mach_msg(&request->Head, MACH_RCV_MSG, 0, max_size,
                      rcv_name, MACH_MSG_TIMEOUT_NONE, MACH_PORT_NULL);
        if (mr == MACH_RCV_TOO_LARGE)
            continue; /* Without MACH_RCV_LARGE the kernel destroys it. */
        if ((mr & ~MACH_MSG_MASK) == MACH_RCV_BODY_ERROR) {
            mach_msg_destroy(&request->Head);
            continue;
        }
        if (mr != MACH_MSG_SUCCESS)
            break;

        /* A generated demux initializes the reply even for MIG_BAD_ID. */
        mig_reply_setup(&request->Head, &reply->Head);
        reply->RetCode = MIG_BAD_ID;
        (void) demux(&request->Head, &reply->Head);
        if (reply->RetCode == MIG_NO_REPLY)
            continue; /* The demux took ownership of the request. */
        if (reply->RetCode == MIG_DESTROY_REQUEST) {
            mach_msg_destroy(&request->Head);
            continue;
        }
        if (reply->RetCode != KERN_SUCCESS) {
            /* Keep the request's reply right for the error response. */
            request->Head.msgh_remote_port = MACH_PORT_NULL;
            mach_msg_destroy(&request->Head);
        }
        if (reply->Head.msgh_size < sizeof(mig_reply_header_t) ||
            reply->Head.msgh_size > max_size) {
            mr = KERN_INVALID_ARGUMENT; /* Broken demux contract. */
            break;
        }
        if (reply->Head.msgh_remote_port == MACH_PORT_NULL) {
            if (reply->Head.msgh_bits & MACH_MSGH_BITS_COMPLEX)
                mach_msg_destroy(&reply->Head);
            continue;
        }

        /* Only send-once replies are guaranteed not to block. */
        mr = mach_msg(&reply->Head, MACH_SEND_MSG |
                      (MACH_MSGH_BITS_REMOTE(reply->Head.msgh_bits) ==
                       MACH_MSG_TYPE_MOVE_SEND_ONCE ? 0 : MACH_SEND_TIMEOUT),
                      reply->Head.msgh_size, 0, MACH_PORT_NULL, 0,
                      MACH_PORT_NULL);
        if (mr == MACH_MSG_SUCCESS)
            continue;
        if (mr == MACH_SEND_INVALID_DEST ||
            (mr & ~MACH_MSG_MASK) == MACH_SEND_TIMED_OUT) {
            mach_msg_destroy(&reply->Head);
            continue;
        }
        /* Other errors indicate an invalid reply or a failed pseudo-copyout.
         * The original interface does not retry these errors. */
        break;
    }
    mig_deallocate(reply_addr, max_size);
out:
    mig_deallocate(request_addr, max_size);
    return mr;
}

#else /* Original hosted implementation. */

extern void *malloc(unsigned int);

/*
 *	Routine:	mach_msg_server
 *	Purpose:
 *		A simple generic server function.
 */

mach_msg_return_t
mach_msg_server(demux, max_size, rcv_name)
    boolean_t (*demux)();
    mach_msg_size_t max_size;
    mach_port_t rcv_name;
{
    register mig_reply_header_t *bufRequest, *bufReply, *bufTemp;
    register mach_msg_return_t mr;

    bufRequest = (mig_reply_header_t *) malloc(max_size);
    if (bufRequest == 0)
	return KERN_RESOURCE_SHORTAGE;
    bufReply = (mig_reply_header_t *) malloc(max_size);
    if (bufReply == 0)
	return KERN_RESOURCE_SHORTAGE;

    for (;;) {
      get_request:
	mr = mach_msg(&bufRequest->Head, MACH_RCV_MSG,
		      0, max_size, rcv_name,
		      MACH_MSG_TIMEOUT_NONE, MACH_PORT_NULL);
	while (mr == MACH_MSG_SUCCESS) {
	    /* we have a request message */

	    (void) (*demux)(&bufRequest->Head, &bufReply->Head);

	    if (bufReply->RetCode != KERN_SUCCESS) {
		if (bufReply->RetCode == MIG_NO_REPLY)
		    goto get_request;

		if (bufReply->RetCode == MIG_DESTROY_REQUEST) {
		    /* destroy request without sending a reply */

		    mach_msg_destroy(&bufRequest->Head);
		    goto get_request;
		}

		/* don't destroy the reply port right,
		   so we can send an error message */
		bufRequest->Head.msgh_remote_port = MACH_PORT_NULL;
		mach_msg_destroy(&bufRequest->Head);
	    }

	    if (bufReply->Head.msgh_remote_port == MACH_PORT_NULL) {
		/* no reply port, so destroy the reply */
		if (bufReply->Head.msgh_bits & MACH_MSGH_BITS_COMPLEX)
		    mach_msg_destroy(&bufReply->Head);

		goto get_request;
	    }

	    /* send reply and get next request */

	    bufTemp = bufRequest;
	    bufRequest = bufReply;
	    bufReply = bufTemp;

	    /*
	     *	We don't want to block indefinitely because the client
	     *	isn't receiving messages from the reply port.
	     *	If we have a send-once right for the reply port, then
	     *	this isn't a concern because the send won't block.
	     *	If we have a send right, we need to use MACH_SEND_TIMEOUT.
	     *	To avoid falling off the kernel's fast RPC path unnecessarily,
	     *	we only supply MACH_SEND_TIMEOUT when absolutely necessary.
	     */

	    mr = mach_msg(&bufRequest->Head,
			  (MACH_MSGH_BITS_REMOTE(bufRequest->Head.msgh_bits) ==
						MACH_MSG_TYPE_MOVE_SEND_ONCE) ?
			  MACH_SEND_MSG|MACH_RCV_MSG :
			  MACH_SEND_MSG|MACH_SEND_TIMEOUT|MACH_RCV_MSG,
			  bufRequest->Head.msgh_size, max_size, rcv_name,
			  0, MACH_PORT_NULL);
	}

	/* a message error occurred */

	switch (mr) {
	  case MACH_SEND_INVALID_DEST:
	  case MACH_SEND_TIMED_OUT:
	    /* the reply can't be delivered, so destroy it */
	    mach_msg_destroy(&bufRequest->Head);
	    break;

	  case MACH_RCV_TOO_LARGE:
	    /* the kernel destroyed the request */
	    break;

	  default:
	    /* should only happen if the server is buggy */
	    free((char *) bufRequest);
	    free((char *) bufReply);
	    return mr;
	}
    }
}

#endif /* AMD64_USER_LIBMACH */
