#define _POSIX_C_SOURCE 200809L
#include "backend.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TIDE_CAM_CONFIG_V1_SIZE (offsetof(tide_cam_config, allow_partial) + sizeof(uint32_t))
#define TIDE_CAM_CONFIG_V2_SIZE (offsetof(tide_cam_config, right_inverted) + sizeof(uint32_t))
_Static_assert(sizeof(tide_cam_config) == TIDE_CAM_CONFIG_V2_SIZE,
               "Add new config sizes explicitly and keep accepting older versions");

int tide_cam_config_size_status(size_t size)
{
    if (size < TIDE_CAM_CONFIG_V1_SIZE) return TIDE_CAM_INVALID;
    if (size == TIDE_CAM_CONFIG_V1_SIZE || size == TIDE_CAM_CONFIG_V2_SIZE) return TIDE_CAM_OK;
    return TIDE_CAM_UNSUPPORTED;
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
    int has_gyro_filter = 0;
    uint32_t exposure_max_us = config->exposure_max_us;
    uint32_t left_inverted = 0, right_inverted = 0;
    const struct {
        const char *name;
        uint32_t *value;
        uint32_t min, max;
    } keys[] = {
        {"exposure_max_us", &exposure_max_us, 1, 50000},
        {"left_inverted", &left_inverted, 0, 1},
        {"right_inverted", &right_inverted, 0, 1},
    };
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
        if (!equal) { status = TIDE_CAM_INVALID; break; }
        char *key_end = equal;
        while (key_end > start && isspace((unsigned char)key_end[-1])) --key_end;
        *key_end = '\0';
        /* This key belongs to the SC7U22 boot script, which validates its value. */
        if (!strcmp(start, "gyro_filter_mode")) {
            has_gyro_filter = 1;
            continue;
        }
        size_t key = 0;
        while (key < sizeof(keys) / sizeof(keys[0]) && strcmp(start, keys[key].name)) ++key;
        if (key == sizeof(keys) / sizeof(keys[0]) || (found & (1u << key))) {
            status = TIDE_CAM_INVALID; break;
        }
        char *value = equal + 1;
        while (isspace((unsigned char)*value)) ++value;
        if (*value < '0' + (int)keys[key].min || *value > '9') {
            status = TIDE_CAM_INVALID; break;
        }
        errno = 0;
        char *end;
        unsigned long parsed = strtoul(value, &end, 10);
        if (keys[key].max == 1 && end != value + 1) { status = TIDE_CAM_INVALID; break; }
        while (isspace((unsigned char)*end)) ++end;
        if (errno || *end || parsed > keys[key].max) {
            status = TIDE_CAM_INVALID;
            break;
        }
        *keys[key].value = (uint32_t)parsed;
        found |= 1u << key;
    }
    if (ferror(file)) status = TIDE_CAM_IO;
    if (fclose(file)) status = TIDE_CAM_IO;
    if (status == TIDE_CAM_OK && !found && !has_gyro_filter) status = TIDE_CAM_INVALID;
    if (status != TIDE_CAM_OK) {
        if (status == TIDE_CAM_IO) message(error, error_size, "Cannot read camera settings");
        else if (error && error_size)
            snprintf(error, error_size, "%s:%u: expected exposure_max_us=1..50000, left_inverted=0/1 or right_inverted=0/1",
                     path, number);
        return status;
    }
    if (config->struct_size == TIDE_CAM_CONFIG_V1_SIZE && (left_inverted || right_inverted)) {
        message(error, error_size, "Camera inversion requires a newer tide_cam_config");
        return TIDE_CAM_UNSUPPORTED;
    }
    config->exposure_max_us = exposure_max_us;
    if (config->struct_size == TIDE_CAM_CONFIG_V2_SIZE) {
        config->left_inverted = left_inverted;
        config->right_inverted = right_inverted;
    }
    message(error, error_size, "");
    return TIDE_CAM_OK;
}
