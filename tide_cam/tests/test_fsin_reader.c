#define _POSIX_C_SOURCE 200809L
#include "fsin_reader.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

static void pause_ms(long ms)
{
    struct timespec delay = {ms / 1000, (ms % 1000) * 1000000};
    nanosleep(&delay, NULL);
}

int main(void)
{
    int fds[2];
    assert(pipe(fds) == 0);
    assert(fcntl(fds[0], F_SETFL, O_NONBLOCK) == 0);
    tide_fsin_reader reader;
    assert(tide_fsin_reader_start(&reader, fds[0]) == 0);
    for (unsigned i = 0; i < 40; ++i) {
        struct iio_event_data event = {.id = 7, .timestamp = (int64_t)i + 1};
        assert(write(fds[1], &event, sizeof(event)) == sizeof(event));
    }
    pause_ms(150);
    for (unsigned i = 0; i < 40; ++i) {
        tide_fsin_event event;
        uint64_t dropped;
        assert(tide_fsin_reader_next(&reader, &event, &dropped) == 1);
        assert(event.event.timestamp == (int64_t)i + 1);
        assert(event.event.id == 7 && dropped == 0);
    }
    for (unsigned i = 0; i < TIDE_FSIN_QUEUE_CAPACITY + 64; ++i) {
        struct iio_event_data event = {.id = 7, .timestamp = (int64_t)i + 1};
        assert(write(fds[1], &event, sizeof(event)) == sizeof(event));
    }
    pause_ms(150);
    tide_fsin_event event;
    uint64_t dropped = 0;
    assert(tide_fsin_reader_next(&reader, &event, &dropped) == -1);
    assert(dropped == 64);
    tide_fsin_reader_stop(&reader);
    close(fds[0]); close(fds[1]);
    puts("FSIN reader preserves buffered events and reports overflow");
    return 0;
}
