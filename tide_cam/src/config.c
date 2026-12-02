#define _POSIX_C_SOURCE 200809L
#include "backend.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TIDE_CAM_CONFIG_V1_SIZE (offsetof(tide_cam_config, allow_partial) + sizeof(uint32_t))
#define TIDE_CAM_CONFIG_V2_SIZE (offsetof(tide_cam_config, isp_gain_q10) + sizeof(uint32_t))
#define TIDE_CAM_CONFIG_V3_SIZE (offsetof(tide_cam_config, auto_exposure) + sizeof(uint32_t))
_Static_assert(offsetof(tide_cam_config, analog_gain_q10) == TIDE_CAM_CONFIG_V1_SIZE &&
               offsetof(tide_cam_config, auto_exposure) == TIDE_CAM_CONFIG_V2_SIZE &&
               sizeof(tide_cam_config) == TIDE_CAM_CONFIG_V3_SIZE,
               "Add new config sizes explicitly and keep accepting v1/v2/v3");

int tide_cam_config_size_status(size_t size)
{
    if (size < TIDE_CAM_CONFIG_V1_SIZE) return TIDE_CAM_INVALID;
    return size == TIDE_CAM_CONFIG_V1_SIZE || size == TIDE_CAM_CONFIG_V2_SIZE || size == TIDE_CAM_CONFIG_V3_SIZE
        ? TIDE_CAM_OK : TIDE_CAM_UNSUPPORTED;
}

static void message(char *error, uint32_t size, const char *value)
{
    if (error && size) snprintf(error, size, "%s", value);
}

int tide_cam_config_load_file(const char *path, tide_cam_config *config,
                              char *error, uint32_t error_size)
{
    if (!path || !*path || !config) {
        message(error, error_size, "Configuration path and config are required");
        return TIDE_CAM_INVALID;
    }
    int status = tide_cam_config_size_status(config->struct_size);
    if (status) {
        message(error, error_size, "Invalid or unsupported camera configuration size");
        return status;
    }
    FILE *file = fopen(path, "r");
    if (!file) {
        int code = errno;
        if (error && error_size)
            snprintf(error, error_size, "%s: %s", path, strerror(code));
        return code == ENOENT ? TIDE_CAM_NOT_FOUND : TIDE_CAM_IO;
    }
    char line[256];
    unsigned number = 0, found = 0;
    uint32_t limit = 0;
    while (fgets(line, sizeof(line), file)) {
        ++number;
        size_t length = strlen(line);
        if (length && line[length - 1] != '\n' && !feof(file)) {
            status = TIDE_CAM_INVALID;
            break;
        }
        char *start = line;
        while (isspace((unsigned char)*start)) ++start;
        if (!*start || *start == '#') continue;
        char *equal = strchr(start, '=');
        if (!equal || found) { status = TIDE_CAM_INVALID; break; }
        char *key_end = equal;
        while (key_end > start && isspace((unsigned char)key_end[-1])) --key_end;
        if ((size_t)(key_end - start) != strlen("exposure_max_us") ||
            strncmp(start, "exposure_max_us", key_end - start)) {
            status = TIDE_CAM_INVALID;
            break;
        }
        char *value = equal + 1;
        while (isspace((unsigned char)*value)) ++value;
        if (*value < '1' || *value > '9') { status = TIDE_CAM_INVALID; break; }
        errno = 0;
        char *end;
        unsigned long parsed = strtoul(value, &end, 10);
        while (isspace((unsigned char)*end)) ++end;
        if (errno || *end || parsed > 50000 || parsed > UINT_MAX) {
            status = TIDE_CAM_INVALID;
            break;
        }
        limit = (uint32_t)parsed;
        found = 1;
    }
    if (ferror(file)) status = TIDE_CAM_IO;
    if (fclose(file)) status = TIDE_CAM_IO;
    if (status == TIDE_CAM_OK && !found) status = TIDE_CAM_INVALID;
    if (status != TIDE_CAM_OK) {
        if (status == TIDE_CAM_IO) message(error, error_size, "Cannot read camera settings");
        else if (error && error_size)
            snprintf(error, error_size, "%s:%u: expected one exposure_max_us=1..50000", path, number);
        return status;
    }
    config->exposure_max_us = limit;
    message(error, error_size, "");
    return TIDE_CAM_OK;
}
