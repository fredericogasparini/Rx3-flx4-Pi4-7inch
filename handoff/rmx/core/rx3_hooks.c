/* SPDX-License-Identifier: MPL-2.0 */
/* Detours into the player's code, and the log. */
#include "rx3_core.h"

uint64_t rx3_now_us(void)
{
    struct { long seconds, microseconds; } value;
    if (gettimeofday(&value, 0)) return 0;
    return (uint64_t)(unsigned long)value.seconds * 1000000u + (uint64_t)(unsigned long)value.microseconds;
}

#define LOG_PREFIX "RX3 rmx: "

/* One write per line, so lines from different threads never interleave. */
void rx3_log_line(const char *message)
{
    char buffer[256];
    size_t n = sizeof(LOG_PREFIX) - 1u, m = strlen(message);
    memcpy(buffer, LOG_PREFIX, n);
    if (m > sizeof(buffer) - n - 1u) m = sizeof(buffer) - n - 1u;
    memcpy(buffer + n, message, m);
    n += m;
    buffer[n++] = '\n';
    (void)write(2, buffer, n);
}

void rx3_log_number(const char *label, unsigned long value)
{
    char buffer[160], digits[12];
    size_t n = 0;
    int d = 0;
    while (label[n] && n < sizeof(buffer) - sizeof(digits)) { buffer[n] = label[n]; n++; }
    do { digits[d++] = (char)('0' + value % 10u); value /= 10u; } while (value);
    while (d > 0) buffer[n++] = digits[--d];
    buffer[n] = 0;
    rx3_log_line(buffer);
}

static void flush_cache(unsigned long first, unsigned long last)
{
    register unsigned long r0 __asm__("r0") = first;
    register unsigned long r1 __asm__("r1") = last;
    register unsigned long r2 __asm__("r2") = 0;
    register unsigned long r7 __asm__("r7") = 0x0f0002u;   /* __ARM_NR_cacheflush */
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory");
}

/* Eight bytes into the player's code. The page keeps its execute permission (other code runs from it); on a failure
   the old bytes stay. */
static int write_code(unsigned long address, const void *bytes)
{
    uint8_t previous[8];
    unsigned long first = address & ~4095ul, last = (address + 7u) & ~4095ul;
    size_t span = (size_t)(last - first) + 4096u;
    memcpy(previous, (const void *)address, 8);
    if (mprotect((void *)first, span, PROT_READ | PROT_WRITE | PROT_EXEC)) return -1;
    memcpy((void *)address, bytes, 8);
    flush_cache(address, address + 8u);
    if (mprotect((void *)first, span, PROT_READ | PROT_EXEC)) {
        memcpy((void *)address, previous, 8);
        flush_cache(address, address + 8u);
        (void)mprotect((void *)first, span, PROT_READ | PROT_EXEC);
        return -1;
    }
    return 0;
}

/* The trampoline: the two stolen instructions (an ldr rX,[pc,#n] among them gets its literal copied along), then a
   jump to address + 8. The detour itself is ldr pc,[pc,#-4] and the replacement's address. */
void *rx3_hook_install(struct rx3_hook *hook, unsigned long address, const uint8_t guard[8], void *replacement)
{
    if (hook->trampoline || memcmp((const void *)address, guard, 8)) return 0;
    uint32_t *trampoline = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (trampoline == MAP_FAILED) return 0;
    memcpy(trampoline, (const void *)address, 8);
    for (unsigned int i = 0; i < 2u; i++) {
        uint32_t op = trampoline[i];
        if ((op & 0xffff0000u) == 0xe59f0000u && ((op >> 12) & 15u) != 15u) {
            trampoline[4 + i] = *(const uint32_t *)(address + i * 4u + 8u + (op & 0xfffu));
            trampoline[i] = (op & 0xfffff000u) | 8u;   /* pc + 8 + 8: the copy at trampoline[4 + i] */
        }
    }
    trampoline[2] = 0xe51ff004u;                                 /* ldr pc,[pc,#-4] */
    trampoline[3] = (uint32_t)(address + 8u);
    flush_cache((unsigned long)trampoline, (unsigned long)trampoline + 24u);
    uint32_t detour[2] = {0xe51ff004u, (uint32_t)(unsigned long)replacement};
    if (mprotect(trampoline, 4096, PROT_READ | PROT_EXEC) || write_code(address, detour)) {
        munmap(trampoline, 4096);
        return 0;
    }
    hook->address = address;
    memcpy(hook->original, guard, 8);
    hook->trampoline = trampoline;
    return trampoline;
}

void rx3_hook_remove(struct rx3_hook *hook)
{
    if (hook->trampoline && !write_code(hook->address, hook->original)) hook->trampoline = 0;
}
