/* Host stub of the ps5-payload-sdk kernel API, only for the PC tests. Nothing here touches a PS5. */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>
static inline int kernel_proc_copyin(pid_t pid, const void *src, intptr_t dst, size_t len) { (void)pid; (void)src; (void)dst; (void)len; return 0; }
static inline int kernel_proc_copyout(pid_t pid, intptr_t src, void *dst, size_t len) { (void)pid; (void)src; (void)dst; (void)len; return 0; }
