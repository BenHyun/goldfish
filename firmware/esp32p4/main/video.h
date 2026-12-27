#pragma once
// The camera as a stream of RGB565 frames. From Kern's components/video
// (github.com/odudex/kern, MIT, Copyright (c) 2025 Kern Contributors), cut
// down to this board's one sensor.
#include "driver/i2c_master.h"
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
// Called from the stream's own task; the frame is only valid during the call.
typedef void (*video_frame_cb_t)(const uint8_t *rgb565, int width, int height);

esp_err_t video_init(i2c_master_bus_handle_t bus);
esp_err_t video_start(video_frame_cb_t cb, int core);
// Returns once no more frames come (false: the task hangs) and wipes the
// driver's frame buffers.
esp_err_t video_stop(void);
#ifdef __cplusplus
}
#endif
