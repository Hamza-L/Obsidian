#ifndef O_FILE_H
#define O_FILE_H

#include <stdint.h>

typedef uint32_t OFile; // value of 0 is invalid

void file_read(const char* filepath, uint8_t *data, size_t *size);

#endif //O_FILE_H
