#include "input/linux_input.h"

#include <errno.h>
#include <fcntl.h>
#include <libinput.h>
#include <libudev.h>
#include <linux/input-event-codes.h>
#include <linux/kd.h>
#include <sys/ioctl.h>
#include <poll.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#define INPUT_QUEUE_CAP 1024

struct DtmLinuxInput {
    struct udev *udev;
    struct libinput *li;
    int fd;
    int width, height;
    int mx, my;
    bool have_pointer;
    bool touch_active;
    int touch_slot;
    int device_count;

    struct xkb_context *xkb_ctx;
    struct xkb_keymap *xkb_keymap;
    struct xkb_state *xkb_state;
    xkb_mod_index_t mod_shift, mod_ctrl, mod_alt, mod_super;

    uint64_t last_click_ms;
    int last_click_x, last_click_y, last_click_button;
    int click_count;

    uint32_t repeat_sym;
    uint16_t repeat_kc;
    uint8_t repeat_mods;
    bool repeat_active;
    char repeat_text[64];
    uint64_t repeat_next_ms;

    DtmInputEvent q[INPUT_QUEUE_CAP];
    int qh, qt, qc;
};

static int open_restricted(const char *path, int flags, void *user_data)
{
    (void)user_data;
    int fd = open(path, flags | O_CLOEXEC);
    return fd < 0 ? -errno : fd;
}

static void close_restricted(int fd, void *user_data)
{
    (void)user_data;
    close(fd);
}

static const struct libinput_interface input_interface = {
    .open_restricted = open_restricted,
    .close_restricted = close_restricted,
};

static void qpush(DtmLinuxInput *in, const DtmInputEvent *ev)
{
    /* Coalesce mouse motion: a fast pointer must not push anything else
     * (notably key release) out of the queue. */
    if (ev->type == DTM_INPUT_MOUSE_MOVE && in->qc > 0) {
        int last = (in->qt + INPUT_QUEUE_CAP - 1) % INPUT_QUEUE_CAP;
        if (in->q[last].type == DTM_INPUT_MOUSE_MOVE) {
            in->q[last] = *ev;
            return;
        }
    }
    if (in->qc >= INPUT_QUEUE_CAP) {
        /* Full: dropping motion is harmless, dropping keys desyncs state. */
        if (ev->type == DTM_INPUT_MOUSE_MOVE)
            return;
        DTM_WARN("input: queue overflow, dropping event type %d",
                (int)ev->type);
        return;
    }
    in->q[in->qt] = *ev;
    in->qt = (in->qt + 1) % INPUT_QUEUE_CAP;
    in->qc++;
}

static int qpop(DtmLinuxInput *in, DtmInputEvent *out)
{
    if (in->qc <= 0)
        return 0;
    *out = in->q[in->qh];
    in->qh = (in->qh + 1) % INPUT_QUEUE_CAP;
    in->qc--;
    return 1;
}

static bool mod_active(DtmLinuxInput *in, xkb_mod_index_t idx)
{
    return idx != XKB_MOD_INVALID &&
           xkb_state_mod_index_is_active(in->xkb_state, idx,
                                         XKB_STATE_MODS_EFFECTIVE) > 0;
}

static uint8_t current_mods(DtmLinuxInput *in)
{
    uint8_t m = 0;
    if (mod_active(in, in->mod_shift)) m |= DTM_MOD_SHIFT;
    if (mod_active(in, in->mod_ctrl)) m |= DTM_MOD_CTRL;
    if (mod_active(in, in->mod_alt)) m |= DTM_MOD_ALT;
    if (mod_active(in, in->mod_super)) m |= DTM_MOD_SUPER;
    return m;
}

static void queue_key(DtmLinuxInput *in, uint32_t sym, uint8_t mods,
                      bool pressed, bool repeat)
{
    DtmInputEvent ev;
    memset(&ev, 0, sizeof ev);
    ev.type = DTM_INPUT_KEY;
    ev.key = sym;
    ev.mods = mods;
    ev.pressed = pressed;
    ev.repeat = repeat;
    qpush(in, &ev);
}

static void queue_text(DtmLinuxInput *in, const char *text)
{
    if (!text || !*text)
        return;
    DtmInputEvent ev;
    memset(&ev, 0, sizeof ev);
    ev.type = DTM_INPUT_TEXT;
    snprintf(ev.text, sizeof ev.text, "%s", text);
    qpush(in, &ev);
}

static void queue_pointer(DtmLinuxInput *in, DtmInputType type, int button,
                          bool pressed, int clicks, float wx, float wy)
{
    DtmInputEvent ev;
    memset(&ev, 0, sizeof ev);
    ev.type = type;
    ev.x = in->mx;
    ev.y = in->my;
    ev.button = button;
    ev.pressed = pressed;
    ev.clicks = clicks;
    ev.wheel_x = wx;
    ev.wheel_y = wy;
    qpush(in, &ev);
}

static int mouse_button(uint32_t button)
{
    switch (button) {
    case BTN_LEFT: return 1;
    case BTN_MIDDLE: return 2;
    case BTN_RIGHT: return 3;
    default: return 0;
    }
}

static void update_repeat(DtmLinuxInput *in)
{
    if (!in->repeat_active)
        return;
    uint64_t now = dtm_now_ms();
    if (now < in->repeat_next_ms)
        return;
    queue_key(in, in->repeat_sym, in->repeat_mods, true, true);
    if (in->repeat_text[0])
        queue_text(in, in->repeat_text);
    in->repeat_next_ms = now + 33;
}

static void touch_pointer(DtmLinuxInput *in, struct libinput_event *lev,
                          DtmInputType type)
{
    if (in->width <= 0 || in->height <= 0)
        return;
    struct libinput_event_touch *te = libinput_event_get_touch_event(lev);
    int x = (int)libinput_event_touch_get_x_transformed(te, (double)in->width);
    int y = (int)libinput_event_touch_get_y_transformed(te, (double)in->height);
    in->mx = dtm_clampi(x, 0, in->width - 1);
    in->my = dtm_clampi(y, 0, in->height - 1);
    if (type == DTM_INPUT_MOUSE_BUTTON)
        queue_pointer(in, type, 1, true, 1, 0, 0);
    else
        queue_pointer(in, DTM_INPUT_MOUSE_MOVE, 0, false, 0, 0, 0);
}

static void handle_keyboard(DtmLinuxInput *in, struct libinput_event *lev)
{
    if (!in->xkb_state)
        return;
    struct libinput_event_keyboard *ke =
        libinput_event_get_keyboard_event(lev);
    uint32_t code = libinput_event_keyboard_get_key(ke);
    bool pressed = libinput_event_keyboard_get_key_state(ke) ==
                   LIBINPUT_KEY_STATE_PRESSED;
    int kc = (int)code + 8;
    xkb_state_update_key(in->xkb_state, (xkb_keycode_t)kc,
                         pressed ? XKB_KEY_DOWN : XKB_KEY_UP);
    uint32_t sym = xkb_state_key_get_one_sym(in->xkb_state,
                                             (xkb_keycode_t)kc);
    uint8_t mods = current_mods(in);
    if (sym)
        queue_key(in, sym, mods, pressed, false);

    if (!pressed) {
        /* Release stops autorepeat unconditionally for the repeating key;
         * matching by keycode survives layouts where the symbol changed. */
        if (in->repeat_active &&
            (in->repeat_kc == kc || in->repeat_sym == sym))
            in->repeat_active = false;
        return;
    }

    char utf[64] = {0};
    if (!(mods & (DTM_MOD_CTRL | DTM_MOD_ALT | DTM_MOD_SUPER)))
        xkb_state_key_get_utf8(in->xkb_state, (xkb_keycode_t)kc, utf,
                               sizeof utf);
    if (utf[0] && (unsigned char)utf[0] >= 0x20)
        queue_text(in, utf);
    if (sym == XKB_KEY_Shift_L || sym == XKB_KEY_Shift_R ||
        sym == XKB_KEY_Control_L || sym == XKB_KEY_Control_R ||
        sym == XKB_KEY_Alt_L || sym == XKB_KEY_Alt_R ||
        sym == XKB_KEY_Super_L || sym == XKB_KEY_Super_R ||
        sym == XKB_KEY_Meta_L || sym == XKB_KEY_Meta_R ||
        sym == XKB_KEY_Caps_Lock || sym == XKB_KEY_ISO_Level3_Shift)
        return; /* modifier-only: nothing to autorepeat */
    in->repeat_active = sym != 0;
    in->repeat_sym = sym;
    in->repeat_kc = (uint16_t)kc;
    in->repeat_mods = mods;
    in->repeat_text[0] = '\0';
    if (utf[0] && (unsigned char)utf[0] >= 0x20)
        snprintf(in->repeat_text, sizeof in->repeat_text, "%s", utf);
    in->repeat_next_ms = dtm_now_ms() + 500;
}

static void handle_pointer(DtmLinuxInput *in, struct libinput_event *lev)
{
    enum libinput_event_type t = libinput_event_get_type(lev);
    struct libinput_event_pointer *pe = libinput_event_get_pointer_event(lev);
    if (t == LIBINPUT_EVENT_POINTER_MOTION) {
        in->mx += (int)lroundf(libinput_event_pointer_get_dx(pe));
        in->my += (int)lroundf(libinput_event_pointer_get_dy(pe));
        in->mx = dtm_clampi(in->mx, 0, in->width > 0 ? in->width - 1 : 0);
        in->my = dtm_clampi(in->my, 0, in->height > 0 ? in->height - 1 : 0);
        in->have_pointer = true;
        queue_pointer(in, DTM_INPUT_MOUSE_MOVE, 0, false, 0, 0, 0);
        return;
    }
    if (t == LIBINPUT_EVENT_POINTER_MOTION_ABSOLUTE) {
        if (in->width > 0 && in->height > 0) {
            in->mx = (int)libinput_event_pointer_get_absolute_x_transformed(
                pe, (double)in->width);
            in->my = (int)libinput_event_pointer_get_absolute_y_transformed(
                pe, (double)in->height);
        }
        in->have_pointer = true;
        queue_pointer(in, DTM_INPUT_MOUSE_MOVE, 0, false, 0, 0, 0);
        return;
    }
    if (t == LIBINPUT_EVENT_POINTER_BUTTON) {
        uint32_t b = libinput_event_pointer_get_button(pe);
        bool pressed = libinput_event_pointer_get_button_state(pe) ==
                       LIBINPUT_BUTTON_STATE_PRESSED;
        int btn = mouse_button(b);
        if (!btn)
            return;
        if (pressed) {
            uint64_t now = dtm_now_ms();
            if (now - in->last_click_ms < 400 &&
                abs(in->mx - in->last_click_x) < 8 &&
                abs(in->my - in->last_click_y) < 8 &&
                btn == in->last_click_button)
                in->click_count++;
            else
                in->click_count = 1;
            in->last_click_ms = now;
            in->last_click_x = in->mx;
            in->last_click_y = in->my;
            in->last_click_button = btn;
        }
        in->have_pointer = true;
        queue_pointer(in, DTM_INPUT_MOUSE_BUTTON, btn, pressed,
                      in->click_count, 0, 0);
        return;
    }
    if (t == LIBINPUT_EVENT_POINTER_AXIS) {
        float wy = 0.0f, wx = 0.0f;
        if (libinput_event_pointer_has_axis(pe,
                                            LIBINPUT_POINTER_AXIS_SCROLL_VERTICAL)) {
            int disc = libinput_event_pointer_get_axis_value_discrete(
                pe, LIBINPUT_POINTER_AXIS_SCROLL_VERTICAL);
            double v = libinput_event_pointer_get_axis_value(
                pe, LIBINPUT_POINTER_AXIS_SCROLL_VERTICAL);
            /* libinput: positive = away from the user (up), like SDL. */
            wy = disc ? (float)disc : (float)(v / 15.0);
        }
        if (libinput_event_pointer_has_axis(pe,
                                            LIBINPUT_POINTER_AXIS_SCROLL_HORIZONTAL)) {
            int disc = libinput_event_pointer_get_axis_value_discrete(
                pe, LIBINPUT_POINTER_AXIS_SCROLL_HORIZONTAL);
            double v = libinput_event_pointer_get_axis_value(
                pe, LIBINPUT_POINTER_AXIS_SCROLL_HORIZONTAL);
            wx = disc ? (float)disc : (float)(v / 15.0);
        }
        if (wy != 0.0f || wx != 0.0f)
            queue_pointer(in, DTM_INPUT_MOUSE_WHEEL, 0, false, 0, wx, wy);
    }
}

static void configure_device(DtmLinuxInput *in, struct libinput_device *dev)
{
    (void)in;
    if (libinput_device_has_capability(dev, LIBINPUT_DEVICE_CAP_POINTER) &&
        libinput_device_has_capability(dev, LIBINPUT_DEVICE_CAP_TOUCH)) {
        if (libinput_device_config_tap_get_finger_count(dev) > 0)
            libinput_device_config_tap_set_enabled(dev,
                                                   LIBINPUT_CONFIG_TAP_ENABLED);
        libinput_device_config_scroll_set_natural_scroll_enabled(dev, 0);
    }
}

static void handle_event(DtmLinuxInput *in, struct libinput_event *lev)
{
    enum libinput_event_type t = libinput_event_get_type(lev);
    switch (t) {
    case LIBINPUT_EVENT_DEVICE_ADDED:
        in->device_count++;
        configure_device(in, libinput_event_get_device(lev));
        break;
    case LIBINPUT_EVENT_DEVICE_REMOVED:
        if (in->device_count > 0)
            in->device_count--;
        in->repeat_active = false;
        break;
    case LIBINPUT_EVENT_KEYBOARD_KEY:
        handle_keyboard(in, lev);
        break;
    case LIBINPUT_EVENT_POINTER_MOTION:
    case LIBINPUT_EVENT_POINTER_MOTION_ABSOLUTE:
    case LIBINPUT_EVENT_POINTER_BUTTON:
    case LIBINPUT_EVENT_POINTER_AXIS:
        handle_pointer(in, lev);
        break;
    case LIBINPUT_EVENT_TOUCH_DOWN: {
        struct libinput_device *dev = libinput_event_get_device(lev);
        if (libinput_device_has_capability(dev, LIBINPUT_DEVICE_CAP_POINTER))
            break;
        struct libinput_event_touch *te = libinput_event_get_touch_event(lev);
        if (!in->touch_active) {
            in->touch_active = true;
            in->touch_slot = libinput_event_touch_get_slot(te);
            touch_pointer(in, lev, DTM_INPUT_MOUSE_BUTTON);
        }
        break;
    }
    case LIBINPUT_EVENT_TOUCH_MOTION:
        if (in->touch_active)
            touch_pointer(in, lev, DTM_INPUT_MOUSE_MOVE);
        break;
    case LIBINPUT_EVENT_TOUCH_UP:
    case LIBINPUT_EVENT_TOUCH_CANCEL: {
        struct libinput_device *dev = libinput_event_get_device(lev);
        if (libinput_device_has_capability(dev, LIBINPUT_DEVICE_CAP_POINTER))
            break;
        if (in->touch_active) {
            in->touch_active = false;
            queue_pointer(in, DTM_INPUT_MOUSE_BUTTON, 1, false, 1, 0, 0);
        }
        break;
    }
    default:
        break;
    }
}

static void dispatch_events(DtmLinuxInput *in)
{
    libinput_dispatch(in->li);
    struct libinput_event *lev;
    while ((lev = libinput_get_event(in->li)) != NULL) {
        handle_event(in, lev);
        libinput_event_destroy(lev);
    }
}

DtmLinuxInput *dtm_linux_input_create(int width, int height,
                                    char *err, size_t errsz)
{
    DtmLinuxInput *in = calloc(1, sizeof *in);
    if (!in) {
        snprintf(err, errsz, "out of memory");
        return NULL;
    }
    in->width = width > 0 ? width : 1;
    in->height = height > 0 ? height : 1;
    in->mx = in->width / 2;
    in->my = in->height / 2;
    in->touch_slot = -1;

    in->udev = udev_new();
    if (!in->udev) {
        snprintf(err, errsz, "cannot initialize udev");
        dtm_linux_input_destroy(in);
        return NULL;
    }
    in->li = libinput_udev_create_context(&input_interface, in, in->udev);
    if (!in->li) {
        snprintf(err, errsz, "cannot initialize libinput");
        dtm_linux_input_destroy(in);
        return NULL;
    }
    if (libinput_udev_assign_seat(in->li, "seat0") != 0) {
        snprintf(err, errsz, "cannot assign libinput seat seat0");
        dtm_linux_input_destroy(in);
        return NULL;
    }
    in->fd = libinput_get_fd(in->li);

    in->xkb_ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (in->xkb_ctx)
        in->xkb_keymap = xkb_keymap_new_from_names(
            in->xkb_ctx, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (in->xkb_keymap)
        in->xkb_state = xkb_state_new(in->xkb_keymap);
    if (!in->xkb_state)
        DTM_WARN("input: XKB keymap unavailable, keyboard text disabled");
    else {
        in->mod_shift = xkb_keymap_mod_get_index(in->xkb_keymap,
                                                 XKB_MOD_NAME_SHIFT);
        in->mod_ctrl = xkb_keymap_mod_get_index(in->xkb_keymap,
                                                XKB_MOD_NAME_CTRL);
        in->mod_alt = xkb_keymap_mod_get_index(in->xkb_keymap,
                                               XKB_MOD_NAME_ALT);
        in->mod_super = xkb_keymap_mod_get_index(in->xkb_keymap,
                                                 XKB_MOD_NAME_LOGO);
    }

    dispatch_events(in);
    if (in->device_count == 0) {
        snprintf(err, errsz,
                 "libinput found no input devices; add the user to the "
                 "'input' group or grant uaccess");
        dtm_linux_input_destroy(in);
        return NULL;
    }
    DTM_LOG("input: libinput seat0, %d device(s)", in->device_count);
    return in;
}

void dtm_linux_input_destroy(DtmLinuxInput *in)
{
    if (!in)
        return;
    if (in->li)
        libinput_unref(in->li);
    if (in->udev)
        udev_unref(in->udev);
    if (in->xkb_state)
        xkb_state_unref(in->xkb_state);
    if (in->xkb_keymap)
        xkb_keymap_unref(in->xkb_keymap);
    if (in->xkb_ctx)
        xkb_context_unref(in->xkb_ctx);
    free(in);
}

void dtm_linux_input_set_size(DtmLinuxInput *in, int width, int height)
{
    if (!in)
        return;
    in->width = width > 0 ? width : 1;
    in->height = height > 0 ? height : 1;
    in->mx = dtm_clampi(in->mx, 0, in->width - 1);
    in->my = dtm_clampi(in->my, 0, in->height - 1);
}

int dtm_linux_input_fd(const DtmLinuxInput *in)
{
    return in ? in->fd : -1;
}

int dtm_linux_input_device_count(const DtmLinuxInput *in)
{
    return in ? in->device_count : 0;
}

void dtm_linux_input_tick(DtmLinuxInput *in)
{
    if (in)
        update_repeat(in);
}

int dtm_linux_input_timeout(DtmLinuxInput *in, int timeout_ms)
{
    if (!in || !in->repeat_active)
        return timeout_ms;
    int64_t d = (int64_t)in->repeat_next_ms - (int64_t)dtm_now_ms();
    if (d < 0)
        d = 0;
    return d < timeout_ms ? (int)d : timeout_ms;
}

void dtm_linux_input_dispatch(DtmLinuxInput *in)
{
    if (!in || in->fd < 0)
        return;
    struct pollfd p = {.fd = in->fd, .events = POLLIN, .revents = 0};
    if (poll(&p, 1, 0) > 0)
        dispatch_events(in);
}

void dtm_linux_input_wait(DtmLinuxInput *in, int timeout_ms)
{
    if (!in)
        return;
    update_repeat(in);
    /* Always poll libinput, even with a queue backlog: key releases and
     * pointer events must never be delayed behind queued repeats. */
    if (in->fd >= 0) {
        struct pollfd p = {.fd = in->fd, .events = POLLIN, .revents = 0};
        int wait_ms = dtm_linux_input_timeout(in, timeout_ms);
        int r = poll(&p, 1, wait_ms);
        if (r > 0)
            dispatch_events(in);
        else if (r < 0 && errno != EINTR)
            DTM_WARN("input: poll failed: %s", strerror(errno));
    } else if (timeout_ms > 0) {
        poll(NULL, 0, timeout_ms);
    }
    update_repeat(in);
}

int dtm_linux_input_poll(DtmLinuxInput *in, DtmInputEvent *out, int max)
{
    if (!in)
        return 0;
    int n = 0;
    while (n < max && qpop(in, &out[n]))
        n++;
    return n;
}

bool dtm_linux_input_pointer(const DtmLinuxInput *in, int *x, int *y)
{
    if (!in)
        return false;
    if (x) *x = in->mx;
    if (y) *y = in->my;
    return in->have_pointer;
}

int dtm_linux_console_graphics_enter(void)
{
    int fd = open("/dev/tty", O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return -1;
    int mode = KD_TEXT;
    if (ioctl(fd, KDGETMODE, &mode) < 0) {
        close(fd);
        return -1;
    }
    /* Remember the old mode in the low bits is unsafe; backends only need a
     * handle. Store it in the high bits so leave() can restore it. */
    if (ioctl(fd, KDSETMODE, KD_GRAPHICS) < 0) {
        close(fd);
        return -1;
    }
    return fd | ((mode & 0xffff) << 16);
}

void dtm_linux_console_graphics_leave(int handle)
{
    if (handle < 0)
        return;
    int fd = handle & 0xffff;
    int mode = (handle >> 16) & 0xffff;
    if (fd > 2) {
        if (mode != KD_TEXT && mode != KD_GRAPHICS)
            mode = KD_TEXT;
        ioctl(fd, KDSETMODE, mode);
        close(fd);
    }
}
