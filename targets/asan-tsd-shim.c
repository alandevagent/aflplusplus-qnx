/*
 * Toolchain compatibility workaround, linked into every ASan build here (see
 * common.sh). It is not needed without ASan.
 *
 * In our setup (QNX SDP 8.0, the SDK's GCC 12 libasan), ASan builds that create a
 * thread-specific-data key after start-up did not run without it; resource
 * managers create one on their first open().
 *
 * What it does: when realloc() is called from pthread_setspecific(), copy into a
 * new block and leave the old one allocated. That leaks a few bytes once per new
 * key per thread.
 */
#include <dlfcn.h>
#include <stddef.h>
#include <string.h>

extern void *__interceptor_realloc(void *ptr, size_t size);
extern void *__interceptor_malloc(size_t size);
extern size_t __sanitizer_get_allocated_size(const void *ptr);

static const char *setspecific_start;
static size_t setspecific_size;

__attribute__((constructor)) static void find_setspecific(void) {
    Dl_info info;
    void *f = dlsym(RTLD_DEFAULT, "pthread_setspecific");
    if (f != NULL && dladdr(f, &info) && info.dli_saddr != NULL) {
        setspecific_start = info.dli_saddr;
        setspecific_size = 0x400; /* covers the function; it is about 0x200 bytes long */
    }
}

void *realloc(void *ptr, size_t size) {
    const char *caller = __builtin_return_address(0);
    if (ptr != NULL && size != 0 && setspecific_start != NULL && caller >= setspecific_start &&
        caller < setspecific_start + setspecific_size) {
        void *grown = __interceptor_malloc(size);
        if (grown != NULL) {
            size_t old = __sanitizer_get_allocated_size(ptr);
            memcpy(grown, ptr, old < size ? old : size);
        }
        return grown;
    }
    return __interceptor_realloc(ptr, size);
}
