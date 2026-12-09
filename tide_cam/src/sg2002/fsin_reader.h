#ifndef TIDE_FSIN_READER_H
#define TIDE_FSIN_READER_H

#include <linux/iio/events.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>

#define TIDE_FSIN_QUEUE_CAPACITY 4096u

typedef struct {
    struct iio_event_data event;
} tide_fsin_event;

typedef struct {
    int fd;
    pthread_t thread;
    pthread_mutex_t lock;
    atomic_int stop;
    int started;
    int error;
    uint64_t dropped;
    unsigned head, count;
    tide_fsin_event queue[TIDE_FSIN_QUEUE_CAPACITY];
} tide_fsin_reader;

int tide_fsin_reader_start(tide_fsin_reader *reader, int fd);
int tide_fsin_reader_next(tide_fsin_reader *reader, tide_fsin_event *event, uint64_t *dropped);
void tide_fsin_reader_stop(tide_fsin_reader *reader);

#endif
