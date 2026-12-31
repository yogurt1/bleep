// SPDX-License-Identifier: GPL-3.0-or-later
// Shared memory for handing pictures to the terminal. shm_open takes its mode as a
// variable argument, which Blood cannot pass.
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

// Makes `name` hold a copy of `bytes`, readable by this user only. The terminal
// removes it after reading. 0 on success.
int32_t bleep_shm_save(const char *name, const uint8_t *bytes, size_t len) {
    shm_unlink(name);
    int fd = shm_open(name, O_CREAT | O_EXCL | O_RDWR, 0600);
    if (fd < 0) return -1;
    void *to = ftruncate(fd, (off_t)len) ? MAP_FAILED : mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (to == MAP_FAILED) {
        shm_unlink(name);
        return -1;
    }
    memcpy(to, bytes, len);
    munmap(to, len);
    return 0;
}

void bleep_shm_remove(const char *name) { shm_unlink(name); }

int32_t bleep_shm_pid(void) { return (int32_t)getpid(); }
