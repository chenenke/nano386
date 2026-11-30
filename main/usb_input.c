#include "usb_input.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "usb/hid_host.h"
#include "usb/hid_usage_keyboard.h"
#include "usb/hid_usage_mouse.h"

static const char *TAG = "usb_input";

/* Logical display size, portrait native (800x1280). */
#define SCREEN_W 800
#define SCREEN_H 1280

/* Scancode to ascii table (boot protocol, US layout) */
static const uint8_t keycode2ascii[57][2] = {
    {0, 0}, {0, 0}, {0, 0}, {0, 0},
    {'a', 'A'}, {'b', 'B'}, {'c', 'C'}, {'d', 'D'}, {'e', 'E'}, {'f', 'F'},
    {'g', 'G'}, {'h', 'H'}, {'i', 'I'}, {'j', 'J'}, {'k', 'K'}, {'l', 'L'},
    {'m', 'M'}, {'n', 'N'}, {'o', 'O'}, {'p', 'P'}, {'q', 'Q'}, {'r', 'R'},
    {'s', 'S'}, {'t', 'T'}, {'u', 'U'}, {'v', 'V'}, {'w', 'W'}, {'x', 'X'},
    {'y', 'Y'}, {'z', 'Z'},
    {'1', '!'}, {'2', '@'}, {'3', '#'}, {'4', '$'}, {'5', '%'},
    {'6', '^'}, {'7', '&'}, {'8', '*'}, {'9', '('}, {'0', ')'},
    {'\n', '\n'},            /* ENTER */
    {0, 0},                  /* ESC */
    {'\b', 0},               /* BACKSPACE */
    {0, 0},                  /* TAB */
    {' ', ' '},              /* SPACE */
    {'-', '_'}, {'=', '+'}, {'[', '{'}, {']', '}'}, {'\\', '|'}, {'\\', '|'},
    {';', ':'}, {'\'', '"'}, {'`', '~'}, {',', '<'}, {'.', '>'}, {'/', '?'}
};

/* Devices whose boot-protocol request failed stay in report protocol:
 * their reports carry a leading report-ID byte, shifting every field. */
#define NO_BOOT_MAX 4
static hid_host_device_handle_t s_no_boot_dev[NO_BOOT_MAX];
static bool s_no_boot[NO_BOOT_MAX];

static void mark_no_boot(hid_host_device_handle_t h)
{
    for (int i = 0; i < NO_BOOT_MAX; i++) {
        if (s_no_boot_dev[i] == h) {
            return;
        }
        if (!s_no_boot[i]) {
            s_no_boot_dev[i] = h;
            s_no_boot[i] = true;
            return;
        }
    }
}

static void unmark_no_boot(hid_host_device_handle_t h)
{
    for (int i = 0; i < NO_BOOT_MAX; i++) {
        if (s_no_boot[i] && s_no_boot_dev[i] == h) {
            s_no_boot[i] = false;
            s_no_boot_dev[i] = NULL;
        }
    }
}

static bool is_no_boot(hid_host_device_handle_t h)
{
    for (int i = 0; i < NO_BOOT_MAX; i++) {
        if (s_no_boot[i] && s_no_boot_dev[i] == h) {
            return true;
        }
    }
    return false;
}

static volatile bool s_keyboard_connected = false;
static volatile bool s_mouse_connected = false;

/* Latest mouse state, written from the HID task, read from the LVGL task. */
static volatile int32_t s_mouse_x = SCREEN_W / 2;
static volatile int32_t s_mouse_y = SCREEN_H / 2;
static volatile uint8_t s_mouse_buttons = 0;

static QueueHandle_t s_key_queue;

static inline bool modifier_has_shift(uint8_t modifier)
{
    return (modifier & HID_KEY_LEFT_SHIFT) || (modifier & HID_KEY_RIGHT_SHIFT);
}

static bool key_found(const uint8_t *src, uint8_t key, unsigned int length)
{
    for (unsigned int i = 0; i < length; i++) {
        if (src[i] == key) {
            return true;
        }
    }
    return false;
}

static void queue_key(uint32_t key)
{
    if (!s_key_queue) {
        return;
    }
    xQueueSend(s_key_queue, &key, 0);
}

static void keyboard_report_handler(const uint8_t *data, int length, bool report_proto)
{
    /* debug: dump raw reports (first 20, then every 100th, and any with keys) */
    {
        static int s_dump_count = 0;
        bool has_key = false;
        for (int i = 0; i < length && i < 12; i++) {
            if (i >= 2 && data[i] > HID_KEY_ERROR_UNDEFINED && data[i] < 0x68) {
                has_key = true;
            }
        }
        if (has_key || s_dump_count < 20 || (s_dump_count % 100) == 0) {
            ESP_LOGI(TAG, "kb report #%d len=%d sub=%s %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x",
                     s_dump_count, length, report_proto ? "rpt" : "boot",
                     data[0], data[1], data[2], data[3], data[4],
                     data[5], data[6], data[7], length > 8 ? data[8] : 0,
                     length > 9 ? data[9] : 0, length > 10 ? data[10] : 0,
                     length > 11 ? data[11] : 0);
        }
        s_dump_count++;
    }

    /* Dispatch by actual report length: the protocol-set request can fail
     * ambiguously (half-applied), so trust the wire format instead.
     *   boot or report-without-ID: [modifier][reserved][key0..key5]  (8 bytes)
     *   report-with-ID:            [report id][modifier][reserved][key0..key5] */
    const uint8_t *keys;
    const uint8_t *modifier;
    int nkeys;
    (void)report_proto;

    if (length >= 9) {
        modifier = &data[1];
        keys = &data[3];
        nkeys = (length - 3) < HID_KEYBOARD_KEY_MAX ? (length - 3) : HID_KEYBOARD_KEY_MAX;
    } else if (length >= 8) {
        modifier = &data[0];
        keys = &data[2];
        nkeys = HID_KEYBOARD_KEY_MAX;
    } else {
        return;
    }

    static uint8_t prev_keys[HID_KEYBOARD_KEY_MAX] = {0};

    for (int i = 0; i < nkeys; i++) {
        /* newly pressed keys only */
        if (keys[i] > HID_KEY_ERROR_UNDEFINED && !key_found(prev_keys, keys[i], HID_KEYBOARD_KEY_MAX)) {
            uint8_t code = keys[i];
            uint8_t mod = modifier_has_shift(*modifier) ? 1 : 0;
            switch (code) {
            case HID_KEY_ENTER:      queue_key('\n'); break;
            case HID_KEY_DEL:        queue_key('\b'); break;
            case HID_KEY_LEFT:       queue_key(0x10000 | 0x04); break; /* LV_KEY_LEFT */
            case HID_KEY_RIGHT:      queue_key(0x10000 | 0x03); break; /* LV_KEY_RIGHT */
            case HID_KEY_UP:         queue_key(0x10000 | 0x01); break; /* LV_KEY_UP */
            case HID_KEY_DOWN:       queue_key(0x10000 | 0x02); break; /* LV_KEY_DOWN */
            default:
                if (code < sizeof(keycode2ascii) / sizeof(keycode2ascii[0])) {
                    uint8_t ch = keycode2ascii[code][mod];
                    if (ch) {
                        queue_key(ch);
                    }
                }
                break;
            }
        }
    }
    memset(prev_keys, 0, sizeof(prev_keys));
    memcpy(prev_keys, keys, nkeys);
}

static void mouse_report_handler(const uint8_t *data, int length)
{
    /* this wireless mouse sends 7-byte reports (id=0x02):
     *   [02][buttons][X_lo][ (Y<<4) | X_hi ] [00] [00] [00]
     * X = 12-bit two's complement, Y = 4-bit two's complement in the high nibble.
     * The receiver also emits periodic 8-byte junk reports (id 0xb5) that would
     * wedge the button state - reject anything that is not the mouse report. */
    if (length < 4 || data[0] != 0x02) {
        return;
    }
    uint8_t buttons = data[1];
    int dx = (int16_t)((data[2] | ((data[3] & 0x0F) << 8)) << 4) >> 4;   /* sign-extend 12-bit */
    int dy = (((int8_t)(data[3] & 0xF0)) >> 4) * 2;                     /* sign-extend nibble, x2 */

    /* drift guard: sensor noise arrives as endless tiny (<=1) deltas with no
     * buttons; real motion produces bigger deltas quickly. Drop long runs. */
    {
        static int s_tiny_run = 0;
        bool tiny = (dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1);
        if (tiny && (buttons & 0x07) == 0) {
            if (++s_tiny_run > 40) {
                return;
            }
        } else {
            s_tiny_run = 0;
        }
    }
    /* clamp wild jumps from noisy receivers */
    if (dx > 40) dx = 40;
    if (dx < -40) dx = -40;
    if (dy > 40) dy = 40;
    if (dy < -40) dy = -40;
    int32_t x = s_mouse_x + dx;
    int32_t y = s_mouse_y + dy;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= SCREEN_W) x = SCREEN_W - 1;
    if (y >= SCREEN_H) y = SCREEN_H - 1;
    s_mouse_x = x;
    s_mouse_y = y;
    s_mouse_buttons = buttons;
}

static void hid_interface_callback(hid_host_device_handle_t handle,
                                   const hid_host_interface_event_t event,
                                   void *arg)
{
    uint8_t data[64] = {0};
    size_t data_length = 0;
    hid_host_dev_params_t params;
    ESP_ERROR_CHECK(hid_host_device_get_params(handle, &params));

    switch (event) {
    case HID_HOST_INTERFACE_EVENT_INPUT_REPORT:
        ESP_ERROR_CHECK(hid_host_device_get_raw_input_report_data(handle, data, sizeof(data), &data_length));
        if (HID_SUBCLASS_BOOT_INTERFACE == params.sub_class) {
            if (HID_PROTOCOL_KEYBOARD == params.proto) {
                keyboard_report_handler(data, data_length, is_no_boot(handle));
            } else if (HID_PROTOCOL_MOUSE == params.proto) {
                mouse_report_handler(data, data_length);
            }
        } else {
            ESP_LOGW(TAG, "dropped report: subclass=%d proto=%d len=%d", params.sub_class, params.proto, (int)data_length);
        }
        break;
    case HID_HOST_INTERFACE_EVENT_DISCONNECTED:
        ESP_LOGI(TAG, "HID device (proto %d) disconnected", params.proto);
        unmark_no_boot(handle);
        ESP_ERROR_CHECK(hid_host_device_close(handle));
        break;
    case HID_HOST_INTERFACE_EVENT_TRANSFER_ERROR:
        break;
    default:
        break;
    }
}

static void hid_device_callback(hid_host_device_handle_t handle,
                                const hid_host_driver_event_t event,
                                void *arg)
{
    hid_host_dev_params_t params;
    ESP_ERROR_CHECK(hid_host_device_get_params(handle, &params));

    switch (event) {
    case HID_HOST_DRIVER_EVENT_CONNECTED:
        ESP_LOGI(TAG, "HID device connected: proto=%d", params.proto);
        if (params.proto == HID_PROTOCOL_KEYBOARD) {
            s_keyboard_connected = true;
        } else if (params.proto == HID_PROTOCOL_MOUSE) {
            s_mouse_connected = true;
        }

        const hid_host_device_config_t dev_config = {
            .callback = hid_interface_callback,
            .callback_arg = NULL,
        };
        if (params.proto != HID_PROTOCOL_NONE) {
            ESP_ERROR_CHECK(hid_host_device_open(handle, &dev_config));
            /* Do NOT send set_protocol/set_idle class requests: this receiver
             * wedges its keyboard interface on them (needs replug to recover).
             * Report parsing is length-based and protocol-agnostic. */
            ESP_ERROR_CHECK(hid_host_device_start(handle));
        }
        break;
    default:
        break;
    }
}

esp_err_t usb_input_start(void)
{
    s_key_queue = xQueueCreate(64, sizeof(uint32_t));
    if (!s_key_queue) {
        return ESP_ERR_NO_MEM;
    }

    const hid_host_driver_config_t config = {
        .create_background_task = true,
        .task_priority = 5,
        .stack_size = 4096,
        .core_id = 0,
        .callback = hid_device_callback,
        .callback_arg = NULL,
    };
    esp_err_t err = hid_host_install(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "hid_host_install failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "HID host driver installed, waiting for keyboard/mouse");
    return ESP_OK;
}

void usb_input_mouse_get(int32_t *x, int32_t *y, bool *left_button)
{
    if (x) *x = s_mouse_x;
    if (y) *y = s_mouse_y;
    if (left_button) *left_button = (s_mouse_buttons & 0x01) != 0;
}

bool usb_input_key_get(uint32_t *key)
{
    uint32_t k = 0;
    if (s_key_queue && xQueueReceive(s_key_queue, &k, 0) == pdTRUE) {
        if (key) *key = k;
        return true;
    }
    return false;
}

bool usb_input_keyboard_connected(void)
{
    return s_keyboard_connected;
}

bool usb_input_mouse_connected(void)
{
    return s_mouse_connected;
}
