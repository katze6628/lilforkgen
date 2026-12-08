"""Changes to opengnm-psbc (embedded Mesa) to build it with Emscripten (web target). None changes code generation:
they are all operating system ones. Run inside the psbc copy (psbc_wasm), once, before build_wasm.sh."""
import os
def troca(p, a, b):
    s = open(p).read()
    if b in s: return
    assert s.count(a) == 1, (p, a[:60]); open(p, 'w').write(s.replace(a, b))
# 1) layout check made for 64-bit pointers (on the web target they are 32)
a = '_Static_assert(offsetof(nir_intrinsic_instr, intrinsic) == 56,\n               "PSBC/Mesa NIR layout mismatch");'
troca('libpsbc/psbc_compile.c', a, '#ifndef __EMSCRIPTEN__\n' + a + '\n#endif')
# 2) std::move_backward without the include (Emscripten's libc++ needs it)
s = open('src/amd/compiler/aco_util.h').read()
if '#include <algorithm>' not in s: open('src/amd/compiler/aco_util.h', 'w').write('#include <algorithm>\n' + s)
# 3) file watcher (inotify/eventfd do not exist in the browser; psbc does not use it)
open('src/util/os_file_notify.c', 'w').write(
    '/* LPZ (web target): no file watcher. */\n#include "os_file_notify.h"\n#include <stddef.h>\n'
    'os_file_notifier_t os_file_notifier_create(const char *path, os_file_notify_cb cb, void *data, const char **error_str) { (void)path; (void)cb; (void)data; if (error_str) *error_str = "not supported"; return NULL; }\n'
    'void os_file_notifier_destroy(os_file_notifier_t notifier) { (void)notifier; }\n')
# 4) Linux-specific thread priority and CPU detection
troca('src/util/u_queue.c', '#if defined(__linux__)\n   if (queue->flags & UTIL_QUEUE_INIT_USE_MINIMUM_PRIORITY) {',
      '#if defined(__linux__) && !defined(__EMSCRIPTEN__)\n   if (queue->flags & UTIL_QUEUE_INIT_USE_MINIMUM_PRIORITY) {')
troca('src/util/u_cpu_detect.c', '#if DETECT_OS_LINUX\n#include <sys/auxv.h>', '#if DETECT_OS_LINUX && !defined(__EMSCRIPTEN__)\n#include <sys/auxv.h>')
print('psbc adjusted for the web target')
