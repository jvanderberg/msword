#pragma once

/* Writes a 24-bit bottom-up BMP from RGBA8888 pixels (byte order R,G,B,A).
 * Returns 1 on success. Header-only so both the stub and the backend can
 * dump screenshots without another dependency. */

#include <stdint.h>
#include <stdio.h>

static int BmpWriteRgba(const char *path, const uint8_t *rgba, int width,
                        int height, int pitch_bytes) {
    const int row_bytes = ((width * 3 + 3) / 4) * 4;
    const uint32_t pixel_bytes = (uint32_t)row_bytes * (uint32_t)height;
    const uint32_t data_offset = 14 + 40;
    const uint32_t file_size = data_offset + pixel_bytes;
    uint8_t header[54] = {0};
    FILE *file;
    int x, y;

    header[0] = 'B';
    header[1] = 'M';
    header[2] = (uint8_t)(file_size);
    header[3] = (uint8_t)(file_size >> 8);
    header[4] = (uint8_t)(file_size >> 16);
    header[5] = (uint8_t)(file_size >> 24);
    header[10] = (uint8_t)data_offset;
    header[14] = 40;
    header[18] = (uint8_t)(width);
    header[19] = (uint8_t)(width >> 8);
    header[20] = (uint8_t)(width >> 16);
    header[21] = (uint8_t)(width >> 24);
    header[22] = (uint8_t)(height);
    header[23] = (uint8_t)(height >> 8);
    header[24] = (uint8_t)(height >> 16);
    header[25] = (uint8_t)(height >> 24);
    header[26] = 1;
    header[28] = 24;
    header[34] = (uint8_t)(pixel_bytes);
    header[35] = (uint8_t)(pixel_bytes >> 8);
    header[36] = (uint8_t)(pixel_bytes >> 16);
    header[37] = (uint8_t)(pixel_bytes >> 24);

    file = fopen(path, "wb");
    if (file == NULL) {
        return 0;
    }
    if (fwrite(header, 1, sizeof(header), file) != sizeof(header)) {
        fclose(file);
        return 0;
    }

    for (y = height - 1; y >= 0; --y) {
        const uint8_t *row = rgba + (size_t)y * (size_t)pitch_bytes;
        uint8_t padded[4] = {0};
        for (x = 0; x < width; ++x) {
            uint8_t bgr[3];
            bgr[0] = row[x * 4 + 2];
            bgr[1] = row[x * 4 + 1];
            bgr[2] = row[x * 4 + 0];
            if (fwrite(bgr, 1, 3, file) != 3) {
                fclose(file);
                return 0;
            }
        }
        if (fwrite(padded, 1, (size_t)(row_bytes - width * 3), file) !=
            (size_t)(row_bytes - width * 3)) {
            fclose(file);
            return 0;
        }
    }

    fclose(file);
    return 1;
}
