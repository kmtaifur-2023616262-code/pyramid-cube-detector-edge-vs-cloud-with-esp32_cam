/*
  ESP32-CAM (AI-Thinker) + OV3660
  Approach A: Pure Edge AI (Edge Impulse FOMO, Serial Monitor Output)

  Arduino IDE settings:
    Board            : AI Thinker ESP32-CAM
    PSRAM            : Enabled
    Partition Scheme : Huge APP (3MB No OTA/1MB SPIFFS)
*/

#include <Pyramid_Cube_FOMO_inferencing.h>
#include "esp_camera.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

#define DEF_FRAME_SIZE    FRAMESIZE_HQVGA   // 240x176
#define DEF_JPEG_QUALITY  10
#define DEF_VFLIP         1
#define DEF_HMIRROR       0
#define DEF_AWB           1
#define DEF_WB_MODE       0
#define DEF_AEC           0
#define DEF_AEC_VALUE     946
#define DEF_AGC           0
#define DEF_AGC_GAIN      10

#define CONF_THRESHOLD    0.35f
#define MAX_RGB_BYTES     (320 * 240 * 3)

#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

uint8_t* rgb_buf = NULL;
uint8_t* ei_buf  = NULL;

// Bounds-safe RGB888 Squash resize (matches Edge Impulse Squash mode)
void resize_rgb888(const uint8_t* src, int sw, int sh,
                   uint8_t* dst, int dw, int dh) {
  for (int y = 0; y < dh; y++) {
    int sy = (y * sh) / dh;
    for (int x = 0; x < dw; x++) {
      int sx = (x * sw) / dw;
      const uint8_t* sp = src + (sy * sw + sx) * 3;
      uint8_t* dp = dst + (y * dw + x) * 3;
      dp[0] = sp[0];
      dp[1] = sp[1];
      dp[2] = sp[2];
    }
  }
}

static int ei_camera_get_data(size_t offset, size_t length, float *out_ptr) {
  size_t pixel_ix = offset * 3;
  size_t pixels_left = length;
  size_t out_ptr_ix = 0;
  while (pixels_left != 0) {
    out_ptr[out_ptr_ix] = (ei_buf[pixel_ix + 2] << 16) +
                          (ei_buf[pixel_ix + 1] << 8)  +
                           ei_buf[pixel_ix];
    out_ptr_ix++; pixel_ix += 3; pixels_left--;
  }
  return 0;
}

bool initCamera() {
  camera_config_t config = {};
  config.ledc_channel = LEDC_CHANNEL_0; config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM; config.pin_d1 = Y3_GPIO_NUM; config.pin_d2 = Y4_GPIO_NUM; config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM; config.pin_d5 = Y7_GPIO_NUM; config.pin_d6 = Y8_GPIO_NUM; config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM; config.pin_pclk = PCLK_GPIO_NUM; config.pin_vsync = VSYNC_GPIO_NUM; config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM; config.pin_sccb_scl = SIOC_GPIO_NUM; config.pin_pwdn = PWDN_GPIO_NUM; config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000; config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = DEF_FRAME_SIZE; config.jpeg_quality = DEF_JPEG_QUALITY;
  if (!psramFound()) return false;
  config.fb_count = 2; config.fb_location = CAMERA_FB_IN_PSRAM; config.grab_mode = CAMERA_GRAB_LATEST;
  if (esp_camera_init(&config) != ESP_OK) return false;
  sensor_t* s = esp_camera_sensor_get();
  if (s) {
    s->set_framesize(s, DEF_FRAME_SIZE); s->set_quality(s, DEF_JPEG_QUALITY);
    s->set_vflip(s, DEF_VFLIP); s->set_hmirror(s, DEF_HMIRROR);
    s->set_whitebal(s, DEF_AWB); s->set_wb_mode(s, DEF_WB_MODE);
    s->set_exposure_ctrl(s, DEF_AEC); s->set_aec_value(s, DEF_AEC_VALUE);
    s->set_gain_ctrl(s, DEF_AGC); s->set_agc_gain(s, DEF_AGC_GAIN);
  }
  rgb_buf = (uint8_t*)ps_malloc(MAX_RGB_BYTES);
  ei_buf  = (uint8_t*)ps_malloc(EI_CLASSIFIER_INPUT_WIDTH * EI_CLASSIFIER_INPUT_HEIGHT * 3);
  return (rgb_buf && ei_buf);
}

void setup() {
  Serial.begin(115200); delay(1000);
  if (!initCamera()) { Serial.println("Init failed!"); while (true) delay(1000); }
  Serial.println("Pure Edge AI Ready!");
}

void loop() {
  camera_fb_t* fb = esp_camera_fb_get();
  if (!fb) { delay(200); return; }
  size_t w = fb->width, h = fb->height, len = fb->len;
  if (w == 0 || h == 0 || (w * h * 3) > MAX_RGB_BYTES) { esp_camera_fb_return(fb); return; }
  bool ok = fmt2rgb888(fb->buf, len, PIXFORMAT_JPEG, rgb_buf);
  esp_camera_fb_return(fb);
  if (!ok) return;

  resize_rgb888(rgb_buf, w, h, ei_buf, EI_CLASSIFIER_INPUT_WIDTH, EI_CLASSIFIER_INPUT_HEIGHT);

  ei::signal_t signal;
  signal.total_length = EI_CLASSIFIER_INPUT_WIDTH * EI_CLASSIFIER_INPUT_HEIGHT;
  signal.get_data = &ei_camera_get_data;

  ei_impulse_result_t result = { 0 };
  uint32_t t0 = millis();
  if (run_classifier(&signal, &result, false) != EI_IMPULSE_OK) return;
  uint32_t ms = millis() - t0;

  bool found = false;
  for (uint32_t i = 0; i < result.bounding_boxes_count; i++) {
    ei_impulse_result_bounding_box_t bb = result.bounding_boxes[i];
    if (bb.value < CONF_THRESHOLD) continue;
    found = true;
    Serial.printf("FOUND: %s (%.0f%%) at x=%u, y=%u | AI: %u ms\n",
                  bb.label, bb.value * 100.0f, (unsigned)bb.x, (unsigned)bb.y, (unsigned)ms);
  }
  if (!found) Serial.printf("No cube | AI: %u ms\n", (unsigned)ms);
  delay(100);
}