#include "Wire.h"
#include "driver/gpio.h"
#include "esp_rom_sys.h"

/* Open-drain bit-bang: writing 1 releases the line (external pull-up),
 * writing 0 pulls it low. gpio_get_level() still reads the real pin state. */
void TwoWire::_d(void) { esp_rom_delay_us(_freq >= 400000 ? 1 : 3); }

void TwoWire::_set_sda(int v) { gpio_set_level((gpio_num_t)_sda, v ? 1 : 0); }
void TwoWire::_set_scl(int v) { gpio_set_level((gpio_num_t)_scl, v ? 1 : 0); }

void TwoWire::_start(void)
{
    _set_sda(1); _set_scl(1); _d();
    _set_sda(0); _d();
    _set_scl(0); _d();
}

void TwoWire::_stop(void)
{
    _set_sda(0); _d();
    _set_scl(1); _d();
    _set_sda(1); _d();
}

bool TwoWire::_send(uint8_t v)
{
    for (int i = 7; i >= 0; --i) {
        _set_sda((v >> i) & 1); _d();
        _set_scl(1); _d();
        _set_scl(0); _d();
    }
    _set_sda(1); _d();
    _set_scl(1); _d();
    bool ack = gpio_get_level((gpio_num_t)_sda) == 0;
    _set_scl(0); _d();
    return ack;
}

uint8_t TwoWire::_recv(bool ack)
{
    uint8_t v = 0;
    _set_sda(1);
    for (int i = 0; i < 8; ++i) {
        _set_scl(1); _d();
        v = (uint8_t)((v << 1) | (gpio_get_level((gpio_num_t)_sda) ? 1 : 0));
        _set_scl(0); _d();
    }
    _set_sda(ack ? 0 : 1); _d();
    _set_scl(1); _d();
    _set_scl(0); _d();
    _set_sda(1);
    return v;
}

bool TwoWire::begin(int sda, int scl, uint32_t freq)
{
    _sda = sda; _scl = scl;
    _freq = freq ? freq : 100000;
    if (_sda < 0 || _scl < 0) return false;
    gpio_config_t cfg = {};
    cfg.pin_bit_mask = (1ULL << _sda) | (1ULL << _scl);
    cfg.mode = GPIO_MODE_INPUT_OUTPUT_OD;
    cfg.pull_up_en = GPIO_PULLUP_ENABLE;
    cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    cfg.intr_type = GPIO_INTR_DISABLE;
    if (gpio_config(&cfg) != ESP_OK) return false;
    _set_sda(1); _set_scl(1);
    return true;
}

uint8_t TwoWire::endTransmission(bool stop)
{
    _start();
    if (!_send((uint8_t)(_addr << 1))) { if (stop) _stop(); return 2; }
    for (size_t i = 0; i < _txlen; ++i)
        if (!_send(_txbuf[i])) { if (stop) _stop(); return 3; }
    if (stop) _stop();
    return 0;
}

uint8_t TwoWire::requestFrom(int addr, int len, int sendStop)
{
    _rxlen = 0; _rxpos = 0;
    if (len <= 0 || len > (int)sizeof(_rxbuf)) return 0;
    _start();
    if (!_send((uint8_t)(addr << 1 | 1))) { _stop(); return 0; }
    for (int i = 0; i < len; ++i)
        _rxbuf[_rxlen++] = _recv(i + 1 < len);
    if (sendStop) _stop();
    return (uint8_t)_rxlen;
}

void TwoWire::end(void)
{
    if (_sda >= 0) {
        gpio_config_t cfg = {};
        cfg.pin_bit_mask = (1ULL << _sda) | (1ULL << _scl);
        cfg.mode = GPIO_MODE_INPUT;
        cfg.pull_up_en = GPIO_PULLUP_ENABLE;
        cfg.intr_type = GPIO_INTR_DISABLE;
        gpio_config(&cfg);
    }
    _sda = _scl = -1;
}
