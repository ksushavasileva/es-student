#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "pico/stdlib.h"
#include "hardware/spi.h"

// Connections specified by assignment 4.3.1, SPI0, 10 MHz.
enum {
    PIN_MISO = 16, PIN_CS = 17, PIN_SCK = 18, PIN_MOSI = 19,
    PIN_DC = 20, PIN_RESET = 21, PIN_BACKLIGHT = 22
};

static inline void cs(bool enabled) { gpio_put(PIN_CS, !enabled); }
static inline void dc(bool data) { gpio_put(PIN_DC, data); }

static bool command(uint8_t cmd, const uint8_t *args, size_t count) {
    cs(true);
    dc(false);
    bool ok = spi_write_blocking(spi0, &cmd, 1) == 1;
    if (ok && count) {
        dc(true);
        ok = spi_write_blocking(spi0, args, count) == (int)count;
    }
    cs(false);
    return ok;
}

static bool read_command(uint8_t cmd, uint8_t *out, size_t count) {
    cs(true);
    dc(false);
    bool ok = spi_write_blocking(spi0, &cmd, 1) == 1;
    if (ok && count) {
        dc(true);
        ok = spi_read_blocking(spi0, 0x00, out, count) == (int)count;
    }
    cs(false);
    return ok;
}

static void reset_panel(void) {
    gpio_put(PIN_RESET, 0);
    sleep_ms(20);
    gpio_put(PIN_RESET, 1);
    sleep_ms(150);
}

static bool test_bus(void) {
    uint8_t saved = 0, actual = 0;
    bool matched = true;
    if (!read_command(0x0B, &saved, 1)) return false;
    const uint8_t test_values[] = {0x48, 0xA8};
    for (size_t i = 0; i < 2; ++i) {
        if (!command(0x36, &test_values[i], 1) ||
            !read_command(0x0B, &actual, 1) ||
            actual != test_values[i]) {
            matched = false;
            break;
        }
    }
    // Always try to restore the original MADCTL byte.
    bool restored = command(0x36, &saved, 1) &&
                    read_command(0x0B, &actual, 1) && actual == saved;
    return matched && restored;
}

static bool read_id(uint16_t *id) {
    // ILI9341 RDID4 returns a dummy byte, version, then two model bytes.
    uint8_t data[4] = {0};
    if (!read_command(0xD3, data, sizeof data)) return false;
    *id = ((uint16_t)data[2] << 8) | data[3];
    return *id != 0x0000 && *id != 0xFFFF;
}

static void run_command(char *line) {
    // Trim CR/LF and surrounding whitespace.
    size_t n = strlen(line);
    while (n && (line[n-1] == '\r' || line[n-1] == '\n' || line[n-1] == ' '))
        line[--n] = 0;
    char *start = line;
    while (*start == ' ' || *start == '\t') ++start;
    if (!*start) return;

    char *space = strchr(start, ' ');
    char *arg = NULL;
    if (space) {
        *space++ = '\0';
        while (*space == ' ') ++space;
        arg = space;
    }
    if (strcmp(start, "disp_backlight") == 0) {
        if (!arg || (strcmp(arg, "0") && strcmp(arg, "1"))) {
            puts("ERR_ARGS");
        } else {
            gpio_put(PIN_BACKLIGHT, arg[0] == '1');
            puts("OK");
        }
    } else if (strcmp(start, "disp_test_bus") == 0) {
        if (arg && *arg) puts("ERR_ARGS");
        else if (test_bus()) puts("OK MADCTL 0x48 0xA8 RESTORED");
        else puts("ERR_DISPLAY");
    } else if (strcmp(start, "disp_id") == 0) {
        uint16_t id;
        if (arg && *arg) puts("ERR_ARGS");
        else if (read_id(&id)) printf("OK 0x%04X\n", id);
        else puts("ERR_DISPLAY");
    } else {
        puts("ERR_ARGS");
    }
    fflush(stdout);
}

int main(void) {
    stdio_init_all();
    gpio_init(PIN_CS); gpio_set_dir(PIN_CS, GPIO_OUT); cs(false);
    gpio_init(PIN_DC); gpio_set_dir(PIN_DC, GPIO_OUT); dc(true);
    gpio_init(PIN_RESET); gpio_set_dir(PIN_RESET, GPIO_OUT);
    gpio_init(PIN_BACKLIGHT); gpio_set_dir(PIN_BACKLIGHT, GPIO_OUT);
    gpio_put(PIN_BACKLIGHT, 0);
    spi_init(spi0, 10 * 1000 * 1000);
    spi_set_format(spi0, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(PIN_MISO, GPIO_FUNC_SPI);
    gpio_set_function(PIN_SCK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_MOSI, GPIO_FUNC_SPI);
    reset_panel();

    char line[128];
    size_t len = 0;
    while (true) {
        int c = getchar_timeout_us(1000);
        if (c == PICO_ERROR_TIMEOUT) continue;
        if (c == '\n' || c == '\r') {
            if (len) {
                line[len] = '\0';
                puts(line); // Protocol command echo.
                run_command(line);
                len = 0;
            }
        } else if (c >= 32 && c <= 126) {
            if (len < sizeof(line) - 1) line[len++] = (char)c;
            else len = 0;
        }
    }
}
