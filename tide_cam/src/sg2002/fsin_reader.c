#define _POSIX_C_SOURCE 200809L
#include "fsin_reader.h"
#include <errno.h>
#include <poll.h>
#include <string.h>
#include <unistd.h>

static void *reader_main(void *arg)
{
    tide_fsin_reader *reader = arg;
    while (!atomic_load(&reader->stop)) {
        struct pollfd pfd = {reader->fd, POLLIN, 0};
        int ready = poll(&pfd, 1, 50);
        if (ready < 0 && errno == EINTR) continue;
        if (ready == 0) continue;
        if (ready < 0 || (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) {
            pthread_mutex_lock(&reader->lock);
            reader->error = EIO;
            pthread_mutex_unlock(&reader->lock);
            break;
        }
        struct iio_event_data events[32];
        ssize_t n = read(reader->fd, events, sizeof(events));
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (n <= 0 || n % sizeof(events[0])) {
            pthread_mutex_lock(&reader->lock);
            reader->error = EIO;
            pthread_mutex_unlock(&reader->lock);
            break;
        }
        pthread_mutex_lock(&reader->lock);
        for (size_t i = 0; i < (size_t)n / sizeof(events[0]); ++i) {
            if (reader->count == TIDE_FSIN_QUEUE_CAPACITY) {
                ++reader->dropped;
                continue;
            }
            unsigned tail = (reader->head + reader->count) % TIDE_FSIN_QUEUE_CAPACITY;
            reader->queue[tail].event = events[i];
            ++reader->count;
        }
        pthread_mutex_unlock(&reader->lock);
    }
    return NULL;
}

int tide_fsin_reader_start(tide_fsin_reader *reader, int fd)
{
    memset(reader, 0, sizeof(*reader));
    reader->fd = fd;
    atomic_init(&reader->stop, 0);
    int rc = pthread_mutex_init(&reader->lock, NULL);
    if (rc) return rc;
    rc = pthread_create(&reader->thread, NULL, reader_main, reader);
    if (rc) { pthread_mutex_destroy(&reader->lock); return rc; }
    reader->started = 1;
    return 0;
}

int tide_fsin_reader_next(tide_fsin_reader *reader, tide_fsin_event *event, uint64_t *dropped)
{
    pthread_mutex_lock(&reader->lock);
    *dropped = reader->dropped;
    int rc = reader->error || reader->dropped ? -1 : 0;
    if (!rc && reader->count) {
        *event = reader->queue[reader->head];
        reader->head = (reader->head + 1) % TIDE_FSIN_QUEUE_CAPACITY;
        --reader->count;
        rc = 1;
    }
    pthread_mutex_unlock(&reader->lock);
    return rc;
}

void tide_fsin_reader_stop(tide_fsin_reader *reader)
{
    if (!reader->started) return;
    atomic_store(&reader->stop, 1);
    pthread_join(reader->thread, NULL);
    pthread_mutex_destroy(&reader->lock);
    reader->started = 0;
}
