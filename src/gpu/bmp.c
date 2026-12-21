/* 24-bit BMP output and folder creation for frame dumps. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#define MKDIR(p) mkdir(p, 0777)
#endif

#include "frame.h"

static void put16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t* p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

int bmp_write(const char* path, const uint8_t* rgb, int width, int height) {
    if (width <= 0 || height <= 0) return -1;
    uint32_t stride = ((uint32_t)width * 3 + 3) & ~3u;
    uint32_t image = stride * (uint32_t)height;
    uint8_t header[54] = {'B', 'M'};
    put32(header + 2, 54 + image);
    put32(header + 10, 54);
    put32(header + 14, 40);
    put32(header + 18, (uint32_t)width);
    put32(header + 22, (uint32_t)height);
    put16(header + 26, 1);
    put16(header + 28, 24);
    put32(header + 34, image);
    FILE* f = fopen(path, "wb");
    if (!f) return -1;
    int ok = fwrite(header, 1, sizeof(header), f) == sizeof(header);
    uint8_t* line = (uint8_t*)calloc(stride, 1);
    ok = ok && line;
    for (int y = height - 1; ok && y >= 0; --y) {
        const uint8_t* src = rgb + (size_t)y * (size_t)width * 3;
        for (int x = 0; x < width; ++x) {
            line[x * 3 + 0] = src[x * 3 + 2];
            line[x * 3 + 1] = src[x * 3 + 1];
            line[x * 3 + 2] = src[x * 3 + 0];
        }
        ok = fwrite(line, 1, stride, f) == stride;
    }
    free(line);
    if (fclose(f) != 0) ok = 0;
    return ok ? 0 : -1;
}

int make_dirs(const char* path) {
    size_t n = strlen(path);
    if (n == 0 || n >= 4096) return -1;
    char buf[4096];
    memcpy(buf, path, n + 1);
    /* A drive ("C:") or the root isn't a folder to make or check: Windows
       won't stat a bare "C:". */
    size_t first = 1;
    if (n >= 2 && buf[1] == ':') first = n >= 3 && (buf[2] == '\\' || buf[2] == '/') ? 3 : 2;
    for (size_t i = first; i <= n; ++i) {
        if (buf[i] != '/' && buf[i] != '\\' && buf[i] != '\0') continue;
        char saved = buf[i];
        buf[i] = '\0';
        if (MKDIR(buf) != 0 && errno != EEXIST) {
            struct stat st;
            if (stat(buf, &st) != 0) return -1;
        }
        buf[i] = saved;
    }
    struct stat st;
    return stat(path, &st) == 0 && (st.st_mode & S_IFDIR) ? 0 : -1;
}
