// 4.3.3 ILI9341 geometry firmware for Raspberry Pi Pico (RP2040).
// Standalone implementation compatible with the 4.3.1 starter CMakeLists.txt.
// Wiring: SPI0 RX GP16, CS GP17, SCK GP18, TX GP19, DC GP20, RST GP21, LED GP22.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "pico/stdlib.h"
#include "hardware/spi.h"

#define DISPLAY_WIDTH  240u
#define DISPLAY_HEIGHT 320u
#define SPI_BAUD       10000000u
#define CHUNK_PIXELS   64u

enum {
    PIN_MISO = 16, PIN_CS = 17, PIN_SCK = 18, PIN_MOSI = 19,
    PIN_DC = 20, PIN_RESET = 21, PIN_BACKLIGHT = 22
};

typedef uint32_t display_color_t; // RGB888, 0xRRGGBB

typedef struct {
    void *context;
    uint16_t width;
    uint16_t height;
    bool (*write)(void *, uint16_t, uint16_t, uint16_t, uint16_t, const display_color_t *);
    bool (*fill)(void *, uint16_t, uint16_t, uint16_t, uint16_t, display_color_t);
} display_t;

static inline void cs(bool active) { gpio_put(PIN_CS, !active); }
static inline void dc(bool data) { gpio_put(PIN_DC, data); }

static bool bus_start(uint8_t command) {
    cs(true);
    dc(false);
    if (spi_write_blocking(spi0, &command, 1) != 1) {
        cs(false);
        return false;
    }
    dc(true);
    return true;
}

static bool bus_send(const uint8_t *data, size_t count) {
    if (!count) return true;
    return data && spi_write_blocking(spi0, data, count) == (int)count;
}

static void bus_end(void) { cs(false); }

static bool bus_command(uint8_t command, const uint8_t *data, size_t count) {
    if (!bus_start(command)) return false;
    bool ok = bus_send(data, count);
    bus_end();
    return ok;
}

static bool bus_read(uint8_t command, uint8_t *data, size_t count) {
    if (!data || !count || !bus_start(command)) return false;
    bool ok = spi_read_blocking(spi0, 0, data, count) == (int)count;
    bus_end();
    return ok;
}

static bool bus_test(void) {
    uint8_t original = 0, current = 0;
    if (!bus_read(0x0B, &original, 1)) return false;

    const uint8_t patterns[2] = {0x48, 0xA8};
    bool ok = true;
    for (size_t i = 0; i < 2; ++i) {
        if (!bus_command(0x36, &patterns[i], 1) ||
            !bus_read(0x0B, &current, 1) || current != patterns[i]) {
            ok = false;
            break;
        }
    }
    bool restored = bus_command(0x36, &original, 1) &&
                    bus_read(0x0B, &current, 1) && current == original;
    return ok && restored;
}

static bool read_id(uint16_t *id) {
    uint8_t data[4] = {0};
    if (!id || !bus_read(0xD3, data, sizeof(data))) return false;
    *id = (uint16_t)(((uint16_t)data[2] << 8) | data[3]);
    return *id != 0 && *id != 0xFFFF;
}

static void reset_panel(void) {
    gpio_put(PIN_RESET, 1);
    sleep_ms(10);
    gpio_put(PIN_RESET, 0);
    sleep_ms(20);
    gpio_put(PIN_RESET, 1);
    sleep_ms(150);
}

static bool start_panel(void) {
    gpio_put(PIN_BACKLIGHT, 0);
    reset_panel();

    if (!bus_command(0x11, NULL, 0)) return false; // SLPOUT
    sleep_ms(120);
    const uint8_t pixel_format = 0x55;            // COLMOD, 16-bit RGB565
    const uint8_t madctl = 0x48;                  // MADCTL
    if (!bus_command(0x3A, &pixel_format, 1)) return false;
    if (!bus_command(0x36, &madctl, 1)) return false;
    if (!bus_command(0x29, NULL, 0)) return false; // DISPON
    sleep_ms(20);
    gpio_put(PIN_BACKLIGHT, 1);
    return true;
}

static bool valid_window(uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
    return w > 0 && h > 0 && x < DISPLAY_WIDTH && y < DISPLAY_HEIGHT &&
           (uint32_t)x + w <= DISPLAY_WIDTH && (uint32_t)y + h <= DISPLAY_HEIGHT;
}

static uint16_t to_rgb565(uint32_t color) {
    uint16_t r = (uint16_t)((color >> 19) & 0x1F);
    uint16_t g = (uint16_t)((color >> 10) & 0x3F);
    uint16_t b = (uint16_t)((color >> 3) & 0x1F);
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static bool set_window(uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
    uint16_t x1 = (uint16_t)(x + w - 1);
    uint16_t y1 = (uint16_t)(y + h - 1);
    uint8_t col[4] = {(uint8_t)(x >> 8), (uint8_t)x,
                      (uint8_t)(x1 >> 8), (uint8_t)x1};
    uint8_t row[4] = {(uint8_t)(y >> 8), (uint8_t)y,
                      (uint8_t)(y1 >> 8), (uint8_t)y1};
    return bus_command(0x2A, col, sizeof(col)) &&
           bus_command(0x2B, row, sizeof(row));
}

static bool write_area(void *context, uint16_t x, uint16_t y, uint16_t w,
                       uint16_t h, const display_color_t *pixels,
                       display_color_t fill_color, bool fill) {
    (void)context;
    if (!valid_window(x, y, w, h) || (!fill && !pixels)) return false;
    if (!set_window(x, y, w, h)) return false;
    if (!bus_start(0x2C)) return false; // RAMWR, CS held during data transfer

    uint8_t chunk[CHUNK_PIXELS * 2];
    uint32_t total = (uint32_t)w * h;
    if (fill) {
        uint16_t c = to_rgb565(fill_color);
        for (size_t i = 0; i < CHUNK_PIXELS; ++i) {
            chunk[2 * i] = (uint8_t)(c >> 8);
            chunk[2 * i + 1] = (uint8_t)c;
        }
    }

    bool ok = true;
    for (uint32_t offset = 0; offset < total;) {
        uint32_t count = total - offset;
        if (count > CHUNK_PIXELS) count = CHUNK_PIXELS;
        if (!fill) {
            for (uint32_t i = 0; i < count; ++i) {
                uint16_t c = to_rgb565(pixels[offset + i]);
                chunk[2 * i] = (uint8_t)(c >> 8);
                chunk[2 * i + 1] = (uint8_t)c;
            }
        }
        if (!bus_send(chunk, count * 2)) {
            ok = false;
            break;
        }
        offset += count;
    }
    bus_end();
    return ok;
}

static bool display_write(void *context, uint16_t x, uint16_t y, uint16_t w,
                          uint16_t h, const display_color_t *pixels) {
    return write_area(context, x, y, w, h, pixels, 0, false);
}

static bool display_fill(void *context, uint16_t x, uint16_t y,
                         uint16_t w, uint16_t h, display_color_t color) {
    return write_area(context, x, y, w, h, NULL, color, true);
}

static display_t display = {
    .context = NULL,
    .width = DISPLAY_WIDTH,
    .height = DISPLAY_HEIGHT,
    .write = display_write,
    .fill = display_fill,
};

static bool screen(uint32_t color) {
    return display.fill(display.context, 0, 0, display.width, display.height, color);
}

static bool bands(void) {
    const uint16_t third = display.width / 3;
    return display.fill(display.context, 0, 0, third, display.height, 0xFF0000) &&
           display.fill(display.context, third, 0, third, display.height, 0x00FF00) &&
           display.fill(display.context, 2 * third, 0,
                        display.width - 2 * third, display.height, 0x0000FF);
}

static bool parse_hex_color(const char *text, uint32_t *color) {
    if (!text || !color || strlen(text) != 8 || text[0] != '0' ||
        (text[1] != 'x' && text[1] != 'X')) return false;
    for (size_t i = 2; i < 8; ++i) {
        if (!isxdigit((unsigned char)text[i])) return false;
    }
    *color = (uint32_t)strtoul(text + 2, NULL, 16);
    return true;
}

// Geometry is implemented through the same display interface as screen/bands.
static bool contains(uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
    return w > 0 && h > 0 && x < display.width && y < display.height &&
           (uint32_t)x + w <= display.width &&
           (uint32_t)y + h <= display.height;
}

static bool draw_frect(uint16_t x, uint16_t y, uint16_t w,
                       uint16_t h, display_color_t color) {
    if (!contains(x, y, w, h)) return false;
    return display.fill(display.context, x, y, w, h, color);
}

static bool draw_px(uint16_t x, uint16_t y, display_color_t color) {
    return draw_frect(x, y, 1, 1, color);
}

static bool draw_line(uint16_t x0, uint16_t y0, uint16_t x1,
                      uint16_t y1, display_color_t color) {
    // Check BOTH endpoints before writing a single pixel.
    if (!contains(x0, y0, 1, 1) || !contains(x1, y1, 1, 1)) return false;
    int32_t x = x0, y = y0;
    int32_t dx = x1 >= x0 ? (int32_t)x1 - x0 : (int32_t)x0 - x1;
    int32_t dy = y1 >= y0 ? (int32_t)y1 - y0 : (int32_t)y0 - y1;
    int32_t sx = x0 < x1 ? 1 : -1;
    int32_t sy = y0 < y1 ? 1 : -1;
    int32_t err = dx - dy;
    for (;;) {
        if (!draw_px((uint16_t)x, (uint16_t)y, color)) return false;
        if (x == x1 && y == y1) return true;
        int32_t twice = 2 * err;
        if (twice > -dy) { err -= dy; x += sx; }
        if (twice < dx)  { err += dx; y += sy; }
    }
}

static bool draw_rect(uint16_t x, uint16_t y, uint16_t w,
                      uint16_t h, display_color_t color) {
    if (!contains(x, y, w, h)) return false;
    if (h == 1) return draw_frect(x, y, w, 1, color);
    if (w == 1) return draw_frect(x, y, 1, h, color);
    if (!draw_frect(x, y, w, 1, color)) return false;
    if (!draw_frect(x, (uint16_t)(y + h - 1), w, 1, color)) return false;
    if (h > 2) {
        if (!draw_frect(x, (uint16_t)(y + 1), 1,
                        (uint16_t)(h - 2), color)) return false;
        if (!draw_frect((uint16_t)(x + w - 1), (uint16_t)(y + 1),
                        1, (uint16_t)(h - 2), color)) return false;
    }
    return true;
}

// A coordinate is syntactically valid if it is an unsigned decimal uint16.
// A syntactically valid but off-screen coordinate must yield ERR_DISPLAY.
static bool parse_coordinate(const char *s, uint16_t *value) {
    if (!s || !*s || !value) return false;
    uint32_t n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        if (*p < '0' || *p > '9') return false;
        n = n * 10u + (uint32_t)(*p - '0');
        if (n > UINT16_MAX) return false;
    }
    *value = (uint16_t)n;
    return true;
}

static void handle(char *line) {
    char *args[9];
    size_t count = 0;
    char *saveptr = NULL;
    char *token = strtok_r(line, " \t", &saveptr);
    while (token) {
        if (count == 9) {
            puts("ERR_ARGS");
            fflush(stdout);
            return;
        }
        args[count++] = token;
        token = strtok_r(NULL, " \t", &saveptr);
    }
    if (count == 0) return;
    const char *cmd = args[0];

    if (strcmp(cmd, "version") == 0) {
        puts(count == 1 ? "OK 431-display" : "ERR_ARGS");
    } else if (strcmp(cmd, "disp_size") == 0) {
        if (count != 1) puts("ERR_ARGS");
        else printf("OK %u %u\n", display.width, display.height);
    } else if (strcmp(cmd, "disp_screen") == 0) {
        uint32_t color;
        if (count != 2 || !parse_hex_color(args[1], &color)) puts("ERR_ARGS");
        else puts(screen(color) ? "OK" : "ERR_DISPLAY");
    } else if (strcmp(cmd, "disp_backlight") == 0) {
        if (count != 2 || (strcmp(args[1], "0") && strcmp(args[1], "1")))
            puts("ERR_ARGS");
        else { gpio_put(PIN_BACKLIGHT, args[1][0] == '1'); puts("OK"); }
    } else if (strcmp(cmd, "disp_test_bus") == 0) {
        if (count != 1) puts("ERR_ARGS");
        else puts(bus_test() ? "OK MADCTL 0x48 0xA8 RESTORED" : "ERR_DISPLAY");
    } else if (strcmp(cmd, "disp_id") == 0) {
        uint16_t id;
        if (count != 1) puts("ERR_ARGS");
        else if (read_id(&id)) printf("OK ID 0x%04X\n", id);
        else puts("ERR_DISPLAY");
    } else if (strcmp(cmd, "disp_px") == 0) {
        uint16_t x, y;
        uint32_t color;
        if (count != 4 || !parse_coordinate(args[1], &x) ||
            !parse_coordinate(args[2], &y) || !parse_hex_color(args[3], &color)) {
            puts("ERR_ARGS");
        } else puts(draw_px(x, y, color) ? "OK" : "ERR_DISPLAY");
    } else if (strcmp(cmd, "disp_line") == 0 ||
               strcmp(cmd, "disp_rect") == 0 ||
               strcmp(cmd, "disp_frect") == 0) {
        uint16_t a, b, c, d;
        uint32_t color;
        if (count != 6 || !parse_coordinate(args[1], &a) ||
            !parse_coordinate(args[2], &b) || !parse_coordinate(args[3], &c) ||
            !parse_coordinate(args[4], &d) || !parse_hex_color(args[5], &color)) {
            puts("ERR_ARGS");
        } else {
            bool ok = false;
            if (strcmp(cmd, "disp_line") == 0)
                ok = draw_line(a, b, c, d, color);
            else if (strcmp(cmd, "disp_rect") == 0)
                ok = draw_rect(a, b, c, d, color);
            else
                ok = draw_frect(a, b, c, d, color);
            puts(ok ? "OK" : "ERR_DISPLAY");
        }
    } else if (strcmp(cmd, "help") == 0) {
        if (count != 1) puts("ERR_ARGS");
        else puts("OK version disp_size disp_screen disp_backlight disp_test_bus disp_id disp_px disp_line disp_rect disp_frect help");
    } else {
        printf("error: unknown command '%s', try help\n", cmd);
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
    spi_init(spi0, SPI_BAUD);
    spi_set_format(spi0, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(PIN_MISO, GPIO_FUNC_SPI);
    gpio_set_function(PIN_SCK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_MOSI, GPIO_FUNC_SPI);

    if (start_panel()) bands();

    char line[128];
    size_t length = 0;
    bool overflow = false;
    while (true) {
        int c = getchar_timeout_us(1000);
        if (c == PICO_ERROR_TIMEOUT) continue;
        if (c == '\r' || c == '\n') {
            if (overflow) {
                puts("error: command longer than 127 characters or 8 arguments");
            } else if (length) {
                line[length] = 0;
                puts(line); // USB command echo used by es-book display_link.py
                handle(line);
            }
            length = 0;
            overflow = false;
        } else if (c >= 32 && c <= 126) {
            if (length + 1 < sizeof(line)) line[length++] = (char)c;
            else overflow = true;
        }
    }
}
