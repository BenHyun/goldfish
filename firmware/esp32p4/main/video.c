// See video.h for where this comes from.
#include "video.h"
#include "esp_check.h"
#include "esp_video_device.h"
#include "esp_video_init.h"
#include "esp_video_ioctl.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "linux/videodev2.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/time.h>

static const char *TAG = "video";

#define BUFFERS 2
#define DQBUF_TIMEOUT_MS 100
#define STOP_TIMEOUT_MS 1000

static int fd = -1;
static bool ready;
static uint8_t *buffers[BUFFERS];
static size_t buffer_size;
static int width, height;
static video_frame_cb_t frame_cb;
static volatile bool stopping;
static bool streaming;       // STREAMON went through
static bool task_running;    // its end not yet taken from task_done
static SemaphoreHandle_t task_done;

static void wipe_buffers(void) {
  for (int i = 0; i < BUFFERS; i++)
    if (buffers[i]) {
      memset(buffers[i], 0, buffer_size);
      __asm__ volatile("" : : "r"(buffers[i]) : "memory");
    }
}

esp_err_t video_init(i2c_master_bus_handle_t bus) {
  task_done = xSemaphoreCreateBinary();
  if (!task_done)
    return ESP_ERR_NO_MEM;

  esp_video_init_csi_config_t csi = {
      .sccb_config = {.init_sccb = false, .i2c_handle = bus, .freq = 100000},
      .reset_pin = -1,
      .pwdn_pin = -1,
  };
  const esp_video_init_config_t cfg = {.csi = &csi};
  ESP_RETURN_ON_ERROR(esp_video_init(&cfg), TAG, "init");

  fd = open(ESP_VIDEO_MIPI_CSI_DEVICE_NAME, O_RDWR);
  ESP_RETURN_ON_FALSE(fd >= 0, ESP_ERR_NOT_FOUND, TAG, "open: %s", strerror(errno));

  struct v4l2_format fmt = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE};
  ESP_RETURN_ON_FALSE(!ioctl(fd, VIDIOC_G_FMT, &fmt), ESP_FAIL, TAG, "G_FMT");
  width = fmt.fmt.pix.width;
  height = fmt.fmt.pix.height;
  if (fmt.fmt.pix.pixelformat != V4L2_PIX_FMT_RGB565) {
    struct v4l2_format want = {
        .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
        .fmt.pix = {.width = width, .height = height, .pixelformat = V4L2_PIX_FMT_RGB565},
    };
    ESP_RETURN_ON_FALSE(!ioctl(fd, VIDIOC_S_FMT, &want), ESP_FAIL, TAG, "S_FMT");
  }
  ESP_LOGI(TAG, "%dx%d", width, height);

  struct timeval timeout = {.tv_sec = 0, .tv_usec = DQBUF_TIMEOUT_MS * 1000};
  ESP_RETURN_ON_FALSE(!ioctl(fd, VIDIOC_S_DQBUF_TIMEOUT, &timeout), ESP_FAIL, TAG, "DQBUF timeout");

  struct v4l2_requestbuffers req = {
      .count = BUFFERS, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP};
  ESP_RETURN_ON_FALSE(!ioctl(fd, VIDIOC_REQBUFS, &req), ESP_FAIL, TAG, "REQBUFS");
  for (int i = 0; i < BUFFERS; i++) {
    struct v4l2_buffer buf = {
        .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP, .index = i};
    ESP_RETURN_ON_FALSE(!ioctl(fd, VIDIOC_QUERYBUF, &buf), ESP_FAIL, TAG, "QUERYBUF");
    void *p = mmap(NULL, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, buf.m.offset);
    ESP_RETURN_ON_FALSE(p != MAP_FAILED, ESP_ERR_NO_MEM, TAG, "mmap");
    buffers[i] = p;
    buffer_size = buf.length;
  }
  ready = true;
  return ESP_OK;
}

static void stream_task(void *arg) {
  (void)arg;
  while (!stopping) {
    struct v4l2_buffer buf = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP};
    if (ioctl(fd, VIDIOC_DQBUF, &buf)) {
      if (!stopping && (errno == ETIMEDOUT || errno == EPERM))
        continue;
      break;
    }
    if (stopping)
      break;
    if ((buf.flags & V4L2_BUF_FLAG_DONE) && buf.index < BUFFERS)
      frame_cb(buffers[buf.index], width, height);
    if (stopping || ioctl(fd, VIDIOC_QBUF, &buf))
      break;
  }
  xSemaphoreGive(task_done);
  vTaskDelete(NULL);
}

// Waits for the task of a stop that timed out.
static bool task_ended(void) {
  if (task_running && xSemaphoreTake(task_done, pdMS_TO_TICKS(STOP_TIMEOUT_MS)) == pdTRUE)
    task_running = false;
  return !task_running;
}

esp_err_t video_start(video_frame_cb_t cb, int core) {
  if (!ready || streaming || !task_ended())
    return ESP_ERR_INVALID_STATE;
  for (int i = 0; i < BUFFERS; i++) {
    struct v4l2_buffer buf = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
                              .memory = V4L2_MEMORY_MMAP,
                              .index = i,
                              .length = buffer_size};
    ESP_RETURN_ON_FALSE(!ioctl(fd, VIDIOC_QBUF, &buf), ESP_FAIL, TAG, "QBUF");
  }
  int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
  ESP_RETURN_ON_FALSE(!ioctl(fd, VIDIOC_STREAMON, &type), ESP_FAIL, TAG, "STREAMON");
  streaming = true;
  stopping = false;
  frame_cb = cb;
  task_running = true;
  // 8 KB: the sensor's I2C calls go deep
  if (xTaskCreatePinnedToCore(stream_task, "video", 8 * 1024, NULL, 3, NULL, core) != pdPASS) {
    task_running = false;
    video_stop();
    return ESP_ERR_NO_MEM;
  }
  return ESP_OK;
}

esp_err_t video_stop(void) {
  stopping = true;
  if (streaming) {
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (ioctl(fd, VIDIOC_STREAMOFF, &type) && errno != EINVAL)
      ESP_LOGW(TAG, "STREAMOFF: %s", strerror(errno));
    streaming = false;
  }
  bool ended = task_ended();
  wipe_buffers();
  return ended ? ESP_OK : ESP_ERR_TIMEOUT;
}
