/* Minimal read-only vMOST observer for the OPTION key and AudioMaster volume.
 *
 * The head unit has a BMW vmost client library and daemon. We only subscribe
 * to copies of the CCS35up controller status messages (E5.03) and inspect the
 * push-button array: slot 2 is the OPTION key. No controller settings are
 * written.
 *
 * This implementation is written for the way this project uses the library;
 * it does not include or depend on any other project's source code.
 */
#define _GNU_SOURCE
#include "vmost_input.h"

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef void (*VmostCallback)(void* msg, void* user);

typedef struct {
    uint16_t addr;
    uint8_t fblock;
    uint8_t inst;
    uint16_t fkt;
    uint16_t reserved;
    uint32_t op;
    uint16_t len;
    uint16_t reserved2;
    const uint8_t* data;
    uint32_t channel;
} VmostMsg;

#if defined(__arm__)
typedef char vmost_msg_size_check[(sizeof(VmostMsg) == 24) ? 1 : -1];
#endif

static void* g_library;
static int (*p_connect)(VmostCallback, void*, int);
static int (*p_shadow_register)(uint8_t, uint8_t);
static int (*p_fd_get)(int*);
static int (*p_process_messages)(void);
static int (*p_send)(void*);
static int g_started;
static volatile int g_option_pending;
static uint8_t g_button_prev[7];
static int g_volume_known;
static int g_volume_value, g_volume_min, g_volume_max;
static volatile int g_volume_new;

static int load_symbol(void* library, const char* name, void* target, size_t target_size) {
    void* sym = dlsym(library, name);
    if (!sym) return -1;
    if (target_size > sizeof(sym)) return -1;
    memcpy(target, &sym, sizeof(sym));
    return 0;
}

static void controller_buttons(const uint8_t* data, uint16_t len) {
    if (!data) return;
    for (int i = 0; i < 7 && i < (int)len; ++i) {
        uint8_t raw = data[i];
        uint8_t pressed;
        if (raw == 0 || raw == 4) pressed = 0;
        else if (raw >= 1 && raw <= 3) pressed = 1;
        else pressed = g_button_prev[i]; /* 7: no information; keep state */
        if (i == 2 && pressed && !g_button_prev[i]) {
            __sync_lock_test_and_set(&g_option_pending, 1);
        }
        g_button_prev[i] = pressed;
    }
}

static void on_message(void* raw, void* user) {
    (void)user;
    if (!raw) return;
    const VmostMsg* m = (const VmostMsg*)raw;
    if (m->fblock == 0xE5 && m->inst == 0x03 && m->op == 0x0C &&
        (m->fkt == 0xC47 || m->fkt == 0xC4F)) {
        if (m->data && m->len >= 7) controller_buttons(m->data, m->len);
        return;
    }
    if (m->fblock == 0x20 && m->inst == 0x00 && m->op == 0x0C && m->fkt == 0xC08) {
        if (!m->data || m->len < 5) return;
        const uint8_t* d = m->data;
        if (d[0] > 1 || d[1] != 0) return; /* another display or not a whole record */
        int value = d[2], min = d[3], max = d[4];
        if (max <= min || value < min || value > max) return;
        int changed = !g_volume_known || value != g_volume_value;
        g_volume_known = 1;
        g_volume_value = value;
        g_volume_min = min;
        g_volume_max = max;
        if (changed) __sync_lock_test_and_set(&g_volume_new, 1);
    }
}

static int send_get(uint8_t fblock, uint8_t inst, uint16_t function,
                    const uint8_t* data, uint16_t len) {
    VmostMsg m;
    memset(&m, 0, sizeof m);
    m.addr = 0xFFFF;
    m.fblock = fblock;
    m.inst = inst;
    m.fkt = function;
    m.op = 0x01; /* Get: opens vmostd's filter for this function, read-only */
    m.len = len;
    m.data = data;
    return p_send ? p_send(&m) : -1;
}

static void* vmost_thread(void* arg) {
    (void)arg;
    struct stat st;
    if (stat("/var/run/vmost_sockstream", &st) != 0 &&
        stat("/tmp/vmost_sockstream", &st) != 0) {
        return NULL;
    }
    static const char* const library_paths[] = {
        "libvmostclient.so.1",
        "/opt/hmi/lib/libvmostclient.so.1",
        "/opt/hmi/ID5/lib/libvmostclient.so.1",
        "/usr/local/lib/libvmostclient.so.1",
        "/usr/lib/libvmostclient.so.1",
    };
    for (size_t i = 0; i < sizeof(library_paths) / sizeof(library_paths[0]) && !g_library; ++i) {
        g_library = dlopen(library_paths[i], RTLD_NOW | RTLD_LOCAL);
    }
    if (!g_library) {
        fprintf(stderr, "[hud] vmost: %s\n", dlerror() ? dlerror() : "dlopen failed");
        return NULL;
    }
    if (load_symbol(g_library, "vmostConnect", &p_connect, sizeof p_connect) < 0 ||
        load_symbol(g_library, "vmostFblockShadowRegister", &p_shadow_register, sizeof p_shadow_register) < 0 ||
        load_symbol(g_library, "vmostFileDescriptorGet", &p_fd_get, sizeof p_fd_get) < 0 ||
        load_symbol(g_library, "vmostProcessMessages", &p_process_messages, sizeof p_process_messages) < 0 ||
        load_symbol(g_library, "vmostMostMsgSend", &p_send, sizeof p_send) < 0) {
        fprintf(stderr, "[hud] vmost: missing client symbols\n");
        return NULL;
    }
    if (p_connect(on_message, NULL, 0) != 0) {
        fprintf(stderr, "[hud] vmost: connect refused\n");
        return NULL;
    }
    for (uint8_t inst = 1; inst <= 5; inst += 2) p_shadow_register(0xE5, inst);
    p_shadow_register(0x20, 0x00);
    static const uint8_t dummy[4] = {0, 0, 0, 0};
    send_get(0xE5, 0x03, 0xC46, dummy, 0);
    send_get(0xE5, 0x03, 0xC47, dummy, 0);
    send_get(0xE5, 0x03, 0xC4F, dummy, 0);
    /* This Get opens vmostd's filter for the volume level. The Get itself may
     * be refused; later level changes are delivered to us as copies. */
    static const uint8_t volume_record[2] = {0x01, 0x00};
    send_get(0x20, 0x00, 0xC08, volume_record, sizeof volume_record);
    int fd = -1;
    if (p_fd_get(&fd) != 0 || fd < 0) return NULL;
    fcntl(fd, F_SETFD, fcntl(fd, F_GETFD) | FD_CLOEXEC);
    for (;;) {
        struct pollfd pfd;
        pfd.fd = fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        int r = poll(&pfd, 1, 200);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (r > 0 && (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) break;
        if (r > 0 && (pfd.revents & POLLIN)) {
            if (p_process_messages() != 0) break;
        }
    }
    return NULL;
}

void en2_vmost_start(void) {
    if (g_started) return;
    g_started = 1;
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&thread, &attr, vmost_thread, NULL) != 0) {
        g_started = 0;
    }
    pthread_attr_destroy(&attr);
}

int en2_vmost_take_option(void) {
    return __sync_lock_test_and_set(&g_option_pending, 0);
}

int en2_vmost_take_volume(En2Volume* out) {
    if (!__sync_lock_test_and_set(&g_volume_new, 0)) return 0;
    __sync_synchronize();
    if (out) {
        out->value = g_volume_value;
        out->min = g_volume_min;
        out->max = g_volume_max;
    }
    return 1;
}
