#include "plc.h"
#include "s7_client.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

static const char *TAG = "plc";

#define PLC_IP_STR   "192.168.2.1"
#define S7_PORT      102

static plc_state_t s_state;
static volatile bool s_cmd_start, s_cmd_stop;
static volatile int16_t s_cmd_sp_delta;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

static void publish(plc_state_t *st)
{
    portENTER_CRITICAL(&s_mux);
    s_state = *st;
    portEXIT_CRITICAL(&s_mux);
}

plc_state_t plc_get_state(void)
{
    plc_state_t st;
    portENTER_CRITICAL(&s_mux);
    st = s_state;
    portEXIT_CRITICAL(&s_mux);
    return st;
}

void plc_cmd_start(void)      { s_cmd_start = true; }
void plc_cmd_stop(void)       { s_cmd_stop = true; }
void plc_cmd_setpoint_delta(int16_t d) { s_cmd_sp_delta += d; }

/* read-modify-write one bit in a V byte */
static esp_err_t v_write_bit(s7_client_t *c, uint16_t byte_addr, uint8_t bit, bool val)
{
    uint8_t b = 0;
    if (s7_read(c, S7_AREA_DB, 1, byte_addr, 1, &b) != ESP_OK) {
        return ESP_FAIL;
    }
    if (val) {
        b |= (1 << bit);
    } else {
        b &= (uint8_t)~(1 << bit);
    }
    return s7_write(c, S7_AREA_DB, 1, byte_addr, &b, 1);
}

static void plc_task(void *arg)
{
    (void)arg;
    memset(&s_state, 0, sizeof(s_state));
    bool hb = false;

    while (1) {
        s7_client_t c;
        if (s7_connect(&c, PLC_IP_STR, S7_PORT) != ESP_OK) {
            plc_state_t st = { .connected = false };
            publish(&st);
            ESP_LOGW(TAG, "s7 connect failed, retry");
            vTaskDelay(pdMS_TO_TICKS(3000));
            continue;
        }

        plc_state_t st = { .connected = true };
        ESP_LOGI(TAG, "S7 connected");

        while (1) {
            uint8_t v[4];
            bool ok = true;
            ok = ok && s7_read(&c, S7_AREA_DB, 1, 0, 4, v) == ESP_OK;   /* VW0, VW2 */
            uint8_t ib = 0, qb = 0, mb = 0;
            ok = ok && s7_read(&c, S7_AREA_PE, 0, 0, 1, &ib) == ESP_OK;
            ok = ok && s7_read(&c, S7_AREA_PA, 0, 0, 1, &qb) == ESP_OK;
            ok = ok && s7_read(&c, S7_AREA_MK, 0, 0, 1, &mb) == ESP_OK;
            uint8_t sp[2];
            ok = ok && s7_read(&c, S7_AREA_DB, 1, 10, 2, sp) == ESP_OK; /* VW10 setpoint */

            if (!ok) {
                ESP_LOGW(TAG, "poll failed, reconnect");
                break;
            }

            st.connected = true;
            st.vw0 = (int16_t)((v[0] << 8) | v[1]);
            st.vw2 = (int16_t)((v[2] << 8) | v[3]);
            st.ib0 = ib;
            st.qb0 = qb;
            st.mb0 = mb;
            st.vw10 = (int16_t)((sp[0] << 8) | sp[1]);
            st.cycles++;

            /* heartbeat toggle: V101.0 */
            hb = !hb;
            st.hb_state = hb;
            v_write_bit(&c, 101, 0, hb);

            /* execute queued UI commands */
            if (s_cmd_start) {
                s_cmd_start = false;
                v_write_bit(&c, 100, 0, true);
                ESP_LOGI(TAG, "START pulse sent");
            }
            if (s_cmd_stop) {
                s_cmd_stop = false;
                v_write_bit(&c, 100, 1, true);
                ESP_LOGI(TAG, "STOP pulse sent");
            }
            if (s_cmd_sp_delta != 0) {
                portENTER_CRITICAL(&s_mux);
                int16_t d = s_cmd_sp_delta;
                s_cmd_sp_delta = 0;
                portEXIT_CRITICAL(&s_mux);
                int16_t newv = st.vw10 + d;
                uint8_t w[2] = { (uint8_t)(newv >> 8), (uint8_t)newv };
                if (s7_write(&c, S7_AREA_DB, 1, 10, w, 2) == ESP_OK) {
                    st.vw10 = newv;
                }
            }

            publish(&st);
            if ((st.cycles % 15) == 0) {
                ESP_LOGI(TAG, "poll #%u vw10=%d", (unsigned)st.cycles, st.vw10);
            }
            vTaskDelay(pdMS_TO_TICKS(300));
        }

        s7_disconnect(&c);
        plc_state_t down = { .connected = false };
        publish(&down);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void plc_start(void)
{
    xTaskCreate(plc_task, "plc_task", 8192, NULL, 5, NULL);
}
