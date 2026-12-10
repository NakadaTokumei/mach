#ifndef MACH_AMD64_MACHSPL_H
#define MACH_AMD64_MACHSPL_H

/* UP bring-up: all raised SPL levels mask IRQs. The returned token
 * preserves the prior IF state; spl0 enables IRQs only after clock startup. */
typedef int spl_t;
extern spl_t splhigh(void);
extern spl_t splsched(void);
extern spl_t splvm(void);
extern spl_t splimp(void);
extern spl_t splbio(void);
extern spl_t spltty(void);
extern spl_t splclock(void);
extern spl_t splsoftclock(void);
extern spl_t spl0(void);
extern void splx(spl_t);

#endif
