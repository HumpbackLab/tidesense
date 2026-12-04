#include "tidesense.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PHASE_TAU 6.2831853071795864769
#define METER_LIMIT 8192U

void ts_phase_meter(struct ts_phase_sample *sample, unsigned eye, const uint8_t *pixels, unsigned stride)
{
    for (unsigned row = 0; row < 3; ++row) {
        for (unsigned col = 0; col < 4; ++col) {
            unsigned sum = 0, clipped = 0;
            for (unsigned y = 50 + 100 * row; y < 146 + 100 * row; y += 4) {
                for (unsigned x = 56 + 136 * col; x < 176 + 136 * col; x += 4) {
                    unsigned value = pixels[y * stride + x];
                    sum += value;
                    clipped += value >= 250;
                }
            }
            unsigned tile = eye * 12 + row * 4 + col;
            sample->luma[tile] = sum * 100 / 720;
            sample->clipped[tile] = clipped * 1000 / 720;
        }
    }
}

struct series {
    struct ts_phase_sample *data;
    size_t count;
};
struct fit {
    double frequency, score, quality, amplitude, phase, trend;
    unsigned tile;
};

static int load(const char *path, struct series *series)
{
    FILE *file = fopen(path, "rb");
    if (!file) return -1;
    series->data = calloc(METER_LIMIT, sizeof(*series->data));
    if (!series->data) {
        fclose(file);
        return -1;
    }
    series->count = fread(series->data, sizeof(*series->data), METER_LIMIT, file);
    int ok = feof(file) && !ferror(file);
    fclose(file);
    if (!ok || series->count < 150) return -1;
    for (size_t i = 1; i < series->count; ++i)
        if (series->data[i].stamp_ns <= series->data[i-1].stamp_ns) return -1;
    uint64_t duration = series->data[series->count-1].stamp_ns - series->data[0].stamp_ns;
    return series->data[0].stamp_ns && duration >= 1000000000ULL && duration <= 30000000000ULL ? 0 : -1;
}

static double seconds(const struct series *series, size_t index)
{
    return (series->data[index].stamp_ns - series->data[0].stamp_ns) * 1e-9;
}

static int fit_at(const struct series *series, size_t begin, size_t end, double frequency,
                  struct fit result[TS_PHASE_TILES])
{
    double matrix[4][4 + TS_PHASE_TILES] = {{0}};
    double power[TS_PHASE_TILES] = {0}, clipped[TS_PHASE_TILES] = {0};
    double mid = (seconds(series, begin) + seconds(series, end - 1)) / 2;
    for (size_t i = begin; i < end; ++i) {
        double time = seconds(series, i), angle = PHASE_TAU * frequency * time;
        double x[] = {1, time - mid, cos(angle), sin(angle)};
        for (unsigned row = 0; row < 4; ++row) {
            for (unsigned col = 0; col < 4; ++col)
                matrix[row][col] += x[row] * x[col];
            for (unsigned tile = 0; tile < TS_PHASE_TILES; ++tile)
                matrix[row][4 + tile] += x[row] * series->data[i].luma[tile] * 0.01;
        }
        for (unsigned tile = 0; tile < TS_PHASE_TILES; ++tile) {
            double y = series->data[i].luma[tile] * 0.01;
            power[tile] += y * y;
            clipped[tile] += series->data[i].clipped[tile];
        }
    }
    double normal[4][4 + TS_PHASE_TILES];
    memcpy(normal, matrix, sizeof(normal));
    for (unsigned col = 0; col < 4; ++col) {
        unsigned pivot = col;
        for (unsigned row = col + 1; row < 4; ++row)
            if (fabs(matrix[row][col]) > fabs(matrix[pivot][col])) pivot = row;
        if (fabs(matrix[pivot][col]) < 1e-7) return -1;
        for (unsigned k = 0; k < 4 + TS_PHASE_TILES; ++k) {
            double value = matrix[pivot][k];
            matrix[pivot][k] = matrix[col][k];
            matrix[col][k] = value;
        }
        double ratio = matrix[col][col];
        for (unsigned k = col; k < 4 + TS_PHASE_TILES; ++k) matrix[col][k] /= ratio;
        for (unsigned row = 0; row < 4; ++row) {
            if (row == col) continue;
            ratio = matrix[row][col];
            for (unsigned k = col; k < 4 + TS_PHASE_TILES; ++k)
                matrix[row][k] -= ratio * matrix[col][k];
        }
    }
    double count = end - begin;
    double a = normal[0][0], b = normal[0][1], d = normal[1][1];
    double determinant = a * d - b * b;
    for (unsigned tile = 0; tile < TS_PHASE_TILES; ++tile) {
        unsigned k = 4 + tile;
        double y = normal[0][k], xy = normal[1][k];
        double baseline = power[tile] - (d*y*y - 2*b*y*xy + a*xy*xy) / determinant;
        double error = power[tile];
        for (unsigned row = 0; row < 4; ++row)
            error -= matrix[row][k] * normal[row][k];
        double amplitude = hypot(matrix[2][k], matrix[3][k]);
        double quality = baseline > 1e-6 ? fmax(0, 1 - error / baseline) : 0;
        double score = y / count >= 12 && clipped[tile] / count < 50
                     ? quality * fmin(amplitude, 12) : 0;
        result[tile] = (struct fit){frequency, score, quality, amplitude,
                                    atan2(matrix[3][k], matrix[2][k]) / PHASE_TAU,
                                    matrix[1][k], tile};
    }
    return 0;
}

static int choose(const struct series *series, double low, double high, double step,
                  uint32_t excluded, struct fit *fit)
{
    struct fit candidate[TS_PHASE_TILES];
    for (double f = low; f <= high + 1e-9; f += step) {
        if (fit_at(series, 0, series->count, f, candidate)) continue;
        for (unsigned tile = 0; tile < TS_PHASE_TILES; ++tile)
            if (!(excluded & (1U << tile)) && candidate[tile].score > fit->score)
                *fit = candidate[tile];
    }
    return fit->score > 0 ? 0 : -1;
}

static int estimate(const struct series *series, double low, double high, struct fit *fit)
{
    uint32_t excluded = 0;
    for (unsigned attempt = 0; attempt < TS_PHASE_TILES; ++attempt) {
        *fit = (struct fit){0};
        if (choose(series, low, high, 0.025, excluded, fit)) return -1;
        double center = fit->frequency;
        if (choose(series, fmax(low, center - 0.025), fmin(high, center + 0.025),
                   0.001, excluded, fit)) return -1;
        struct fit first[TS_PHASE_TILES], last[TS_PHASE_TILES];
        size_t middle = series->count / 2;
        if (fit->quality >= 0.5 && fit->amplitude >= 0.8 &&
            !fit_at(series, 0, middle, fit->frequency, first) &&
            !fit_at(series, middle, series->count, fit->frequency, last) &&
            fabs(remainder(first[fit->tile].phase - last[fit->tile].phase, 1.0)) <= 0.12)
            return 0;
        /* A moving highlight must not hide a coherent lamp in another tile. */
        excluded |= 1U << fit->tile;
    }
    return -1;
}

static double dark_phase(const struct series *series, const struct fit *fit)
{
    enum { BINS = 24 };
    double luma[BINS] = {0}, best_luma = 256;
    unsigned count[BINS] = {0};
    double middle = seconds(series, series->count - 1) / 2;
    for (size_t i = 0; i < series->count; ++i) {
        double time = seconds(series, i), cycles = time * fit->frequency;
        unsigned bin = (unsigned)((cycles - floor(cycles)) * BINS);
        luma[bin] += 0.01 * series->data[i].luma[fit->tile] - fit->trend * (time - middle);
        ++count[bin];
    }
    unsigned covered = 0, best = BINS;
    for (unsigned i = 0; i < BINS; ++i) {
        if (count[i] < 3) continue;
        ++covered;
        double level = luma[i] / count[i];
        if (level >= 12 && level < best_luma) {
            best = i;
            best_luma = level;
        }
    }
    return covered >= BINS / 2 && best < BINS ? (best + 0.5) / BINS : -1;
}

int ts_phase_fit_files(const char *survey, const char *registration, const char *output)
{
    struct series high = {0}, low = {0};
    struct fit reference = {0}, final = {0};
    int status = -1;
    if (load(survey, &high) || load(registration, &low)) {
        fprintf(stderr, "uvc: incomplete optical phase measurement\n");
        goto done;
    }
    if (low.data[0].stamp_ns <= high.data[high.count-1].stamp_ns ||
        low.data[0].stamp_ns - high.data[high.count-1].stamp_ns > 30000000000ULL) {
        fprintf(stderr, "uvc: phase captures are out of order or more than 30 seconds apart\n");
        goto done;
    }
    if (estimate(&high, 98.0, 102.0, &reference)) {
        fprintf(stderr, "uvc: no stable 98..102 Hz lamp signal in survey (quality=%.3f amplitude=%.3f tile=%u)\n",
                reference.quality, reference.amplitude, reference.tile);
        goto done;
    }
    if (estimate(&low, fmax(98.0, reference.frequency - 0.15),
                       fmin(102.0, reference.frequency + 0.15), &final)) {
        fprintf(stderr, "uvc: no stable registration signal near %.3f Hz (quality=%.3f amplitude=%.3f tile=%u)\n",
                reference.frequency, final.quality, final.amplitude, final.tile);
        goto done;
    }
    double phase = dark_phase(&low, &final);
    if (phase < 0) {
        fprintf(stderr, "uvc: inadequate lamp phase coverage\n");
        goto done;
    }
    uint64_t period = llround(1e9 / final.frequency);
    uint64_t anchor = low.data[0].stamp_ns + llround(phase * period);
    FILE *file = fopen(output, "w");
    if (!file) goto done;
    int length = fprintf(file, "TIDE_PHASE_V1 %" PRIu64 " %" PRIu64 " %" PRIu64 "\n",
                         anchor, period, low.data[low.count-1].stamp_ns);
    status = fclose(file) || length < 0 ? -1 : 0;
    if (!status)
        fprintf(stderr, "uvc: lamp survey=%.3f Hz registration=%.3f Hz fit=%.3f/%.3f\n",
                reference.frequency, final.frequency, reference.quality, final.quality);
done:
    free(high.data);
    free(low.data);
    return status;
}
