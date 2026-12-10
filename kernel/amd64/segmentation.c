#include <machine/cpu.h>
#include <machine/descriptor.h>

#define IST_STACK_SIZE 16384

static uint64_t gdt[AMD64_GDT_COUNT] __attribute__((aligned(16)));
static struct amd64_tss tss __attribute__((aligned(16)));
static uint8_t df_stack[IST_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t nmi_stack[IST_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t mc_stack[IST_STACK_SIZE] __attribute__((aligned(16)));

extern void amd64_load_gdt(const struct amd64_table_ptr *gdtr);

void amd64_tss_set_rsp0(uintptr_t kernel_stack_top)
{
    tss.rsp[0] = kernel_stack_top;
}

/* Bootstrap CPU only. Interrupts must be disabled. */
void amd64_descriptor_init(uintptr_t kernel_stack_top)
{
    struct amd64_table_ptr gdtr;

    amd64_tss_set_rsp0(kernel_stack_top);
    tss.ist[AMD64_IST_DF - 1] = (uintptr_t)(df_stack + sizeof(df_stack));
    tss.ist[AMD64_IST_NMI - 1] = (uintptr_t)(nmi_stack + sizeof(nmi_stack));
    tss.ist[AMD64_IST_MC - 1] = (uintptr_t)(mc_stack + sizeof(mc_stack));
    tss.iomap_base = sizeof(tss); /* no I/O permission bitmap */

    amd64_gdt_build(gdt, &tss);
    gdtr.limit = sizeof(gdt) - 1;
    gdtr.base = (uintptr_t)gdt;
    amd64_load_gdt(&gdtr);
}
