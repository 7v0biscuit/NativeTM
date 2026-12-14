#include "wav.h"

#include <stdio.h>
#include <stdlib.h>

struct WavFile {
    FILE* f;
    int channels;
    int rate;
    uint32_t data_bytes;
};

static void put16(unsigned char* p, uint32_t v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}
static void put32(unsigned char* p, uint32_t v) {
    put16(p, v);
    put16(p + 2, v >> 16);
}

static int write_header(WavFile* w) {
    const uint32_t rate = (uint32_t)w->rate;
    unsigned char h[44] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' '};
    put32(h + 4, 36 + w->data_bytes);
    put32(h + 16, 16);
    put16(h + 20, 1);
    put16(h + 22, (uint32_t)w->channels);
    put32(h + 24, rate);
    put32(h + 28, rate * (uint32_t)w->channels * 2);
    put16(h + 32, (uint32_t)w->channels * 2);
    put16(h + 34, 16);
    h[36] = 'd';
    h[37] = 'a';
    h[38] = 't';
    h[39] = 'a';
    put32(h + 40, w->data_bytes);
    return fwrite(h, 1, sizeof(h), w->f) == sizeof(h) ? 0 : -1;
}

WavFile* wav_open(const char* path, int rate, int channels) {
    FILE* f = fopen(path, "wb");
    if (!f) return NULL;
    WavFile* w = (WavFile*)calloc(1, sizeof(*w));
    if (!w) {
        fclose(f);
        return NULL;
    }
    w->f = f;
    w->channels = channels;
    w->rate = rate;
    if (write_header(w) != 0) {
        fclose(f);
        free(w);
        return NULL;
    }
    return w;
}

int wav_write(WavFile* w, const int16_t* samples, size_t frames) {
    size_t n = frames * (size_t)w->channels;
    for (size_t i = 0; i < n; ++i) {
        unsigned char b[2];
        put16(b, (uint16_t)samples[i]);
        if (fwrite(b, 1, 2, w->f) != 2) return -1;
    }
    w->data_bytes += (uint32_t)(n * 2);
    return 0;
}

int wav_close(WavFile* w) {
    int rc = fseek(w->f, 0, SEEK_SET) == 0 ? write_header(w) : -1;
    if (fclose(w->f) != 0) rc = -1;
    free(w);
    return rc;
}
