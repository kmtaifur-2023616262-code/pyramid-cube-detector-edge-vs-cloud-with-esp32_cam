/*
  ESP32-CAM (AI-Thinker) + OV3660
  Dataset Capture Tool (Press Spacebar to Save Photo)

  Arduino IDE settings:
    Board : AI Thinker ESP32-CAM
    PSRAM : Enabled
*/

#include "esp_camera.h"
#include <WiFi.h>
#include "esp_http_server.h"
#include "lwip/sockets.h"
#include <stdlib.h>
#include <string.h>

#define USE_SOFTAP 1

const char* ssid     = "YOUR_WIFI_NAME";
const char* password = "YOUR_WIFI_PASSWORD";

const char* AP_SSID = "ESP32CAM-CUBE";
const char* AP_PASS = "12345678";

#define DEF_FRAME_SIZE    FRAMESIZE_HQVGA   // 240x176
#define DEF_JPEG_QUALITY  4
#define DEF_VFLIP         1
#define DEF_HMIRROR       0
#define DEF_AWB           1
#define DEF_WB_MODE       0
#define DEF_AEC           0
#define DEF_AEC_VALUE     946
#define DEF_AGC           0
#define DEF_AGC_GAIN      10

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

httpd_handle_t httpd_main   = NULL;
httpd_handle_t httpd_stream = NULL;

static const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Pyramid Cube - Data Capture</title>
<style>
  body{font-family:sans-serif;margin:0;padding:12px;background:#f4f4f4;text-align:center}
  .container{max-width:380px;margin:0 auto;background:#fff;padding:14px;border-radius:10px;box-shadow:0 2px 8px rgba(0,0,0,0.1)}
  #cam{display:block;max-width:100%;height:auto;margin:0 auto 10px;border:2px solid #222;background:#000}
  .hint{background:#eef6ff;border:1px solid #b6d4fe;border-radius:6px;padding:8px;margin-bottom:10px;font-size:13px}
  .count{font-weight:bold;color:#0a58ca;font-size:15px}
  button{padding:8px 14px;font-size:13px;border:none;border-radius:6px;background:#0a58ca;color:#fff;cursor:pointer}
  #status{font-size:12px;color:#555;margin-top:8px;min-height:16px}
</style>
</head>
<body>
<div class="container">
  <h3 style="margin:0 0 8px">Pyramid Cube - Data Capture</h3>
  <img id="cam">
  <div class="hint">Press <b>Spacebar</b> to save photo<br><span class="count">Saved: <span id="capCount">0</span></span></div>
  <button id="capBtn">Save Photo (Space)</button>
  <div id="status">Ready</div>
</div>
<script>
  const img = document.getElementById('cam');
  const streamUrl = 'http://' + location.hostname + ':81/stream';
  img.src = streamUrl;
  img.onerror = () => setTimeout(() => { img.src = streamUrl + '?t=' + Date.now(); }, 500);

  const statusEl = document.getElementById('status'), capCountEl = document.getElementById('capCount');
  let capCount = 0, capturing = false;

  async function capturePhoto() {
    if (capturing) return; capturing = true;
    try {
      const res = await fetch('/capture?t=' + Date.now());
      if (!res.ok) throw new Error();
      const blob = await res.blob();
      capCount++;
      const fname = 'cube_' + String(capCount).padStart(3, '0') + '.jpg';
      const url = URL.createObjectURL(blob);
      const a = document.createElement('a'); a.href = url; a.download = fname;
      document.body.appendChild(a); a.click(); a.remove();
      setTimeout(() => URL.revokeObjectURL(url), 1000);
      capCountEl.textContent = capCount;
      statusEl.textContent = 'Saved: ' + fname;
    } catch { statusEl.textContent = 'Capture error!'; }
    finally { capturing = false; }
  }

  document.addEventListener('keydown', (e) => { if (e.code === 'Space' && !e.repeat) { e.preventDefault(); capturePhoto(); } });
  document.getElementById('capBtn').addEventListener('click', (e) => { e.target.blur(); capturePhoto(); });
</script>
</body>
</html>
)rawliteral";

static esp_err_t index_handler(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/html");
  return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t capture_handler(httpd_req_t* req) {
  camera_fb_t* fb = esp_camera_fb_get();
  if (!fb) { httpd_resp_send_500(req); return ESP_FAIL; }
  httpd_resp_set_type(req, "image/jpeg");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  esp_err_t res = httpd_resp_send(req, (const char*)fb->buf, fb->len);
  esp_camera_fb_return(fb);
  return res;
}

static const char* STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=frame";
static const char* STREAM_BOUNDARY     = "\r\n--frame\r\n";

static esp_err_t stream_handler(httpd_req_t* req) {
  esp_err_t res = httpd_resp_set_type(req, STREAM_CONTENT_TYPE);
  if (res != ESP_OK) return res;
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  int fd = httpd_req_to_sockfd(req); int one = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  char hdr[112];
  while (true) {
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) { res = ESP_FAIL; break; }
    int hlen = snprintf(hdr, sizeof(hdr), "%sContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n", STREAM_BOUNDARY, (unsigned)fb->len);
    res = httpd_resp_send_chunk(req, hdr, hlen);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, (const char*)fb->buf, fb->len);
    esp_camera_fb_return(fb);
    if (res != ESP_OK) break;
  }
  return res;
}

void startServers() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.lru_purge_enable = true; config.stack_size = 8192;
  httpd_uri_t index_uri   = { .uri = "/",        .method = HTTP_GET, .handler = index_handler,   .user_ctx = NULL };
  httpd_uri_t capture_uri = { .uri = "/capture", .method = HTTP_GET, .handler = capture_handler, .user_ctx = NULL };
  httpd_uri_t stream_uri  = { .uri = "/stream",  .method = HTTP_GET, .handler = stream_handler,  .user_ctx = NULL };
  config.server_port = 80;
  if (httpd_start(&httpd_main, &config) == ESP_OK) {
    httpd_register_uri_handler(httpd_main, &index_uri);
    httpd_register_uri_handler(httpd_main, &capture_uri);
  }
  config.server_port = 81; config.ctrl_port += 1;
  if (httpd_start(&httpd_stream, &config) == ESP_OK) httpd_register_uri_handler(httpd_stream, &stream_uri);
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
  config.fb_count = psramFound() ? 2 : 1;
  config.fb_location = psramFound() ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  config.grab_mode = psramFound() ? CAMERA_GRAB_LATEST : CAMERA_GRAB_WHEN_EMPTY;
  if (esp_camera_init(&config) != ESP_OK) return false;
  sensor_t* s = esp_camera_sensor_get();
  if (s) {
    s->set_framesize(s, DEF_FRAME_SIZE); s->set_quality(s, DEF_JPEG_QUALITY);
    s->set_vflip(s, DEF_VFLIP); s->set_hmirror(s, DEF_HMIRROR);
    s->set_whitebal(s, DEF_AWB); s->set_wb_mode(s, DEF_WB_MODE);
    s->set_exposure_ctrl(s, DEF_AEC); s->set_aec_value(s, DEF_AEC_VALUE);
    s->set_gain_ctrl(s, DEF_AGC); s->set_agc_gain(s, DEF_AGC_GAIN);
  }
  return true;
}

void setup() {
  Serial.begin(115200);
  if (!initCamera()) { delay(3000); ESP.restart(); }
#if USE_SOFTAP
  WiFi.mode(WIFI_AP); WiFi.setSleep(false); WiFi.softAP(AP_SSID, AP_PASS);
#else
  WiFi.mode(WIFI_STA); WiFi.setSleep(false); WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) delay(300);
#endif
  startServers();
}
void loop() { delay(1000); }