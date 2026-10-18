/*
 * Shadow of CMSIS core_cm7.h for the host build.
 *
 * The SCB_*DCache* functions write to the System Control Block at 0xE000ED00,
 * which segfaults on the host. Their bodies are guarded by __DCACHE_PRESENT,
 * so clearing it here turns cache maintenance into no-ops. Cache coherency
 * stays a hardware concern.
 */
#undef __DCACHE_PRESENT
#define __DCACHE_PRESENT 0U
#undef __ICACHE_PRESENT
#define __ICACHE_PRESENT 0U

#include_next "core_cm7.h"
