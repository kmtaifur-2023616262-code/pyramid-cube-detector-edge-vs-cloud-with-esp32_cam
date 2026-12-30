/*
  ESP32-CAM (AI-Thinker) + OV3660
  Live Camera Parameter Tuner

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
<title>Pyramid Cube - Camera Tuner</title>
<style>
  body{font-family:sans-serif;margin:0;padding:12px;background:#f4f4f4;text-align:center}
  .container{max-width:380px;margin:0 auto;background:#fff;padding:14px;border-radius:10px;box-shadow:0 2px 8px rgba(0,0,0,0.1)}
  #cam{display:block;max-width:100%;height:auto;margin:0 auto 12px;border:2px solid #222;background:#000}
  .row{display:flex;align-items:center;justify-content:space-between;margin:8px 0;font-size:14px;text-align:left}
  .row label{width:45%}
  .row input[type=range]{width:40%}
  .row select{width:52%;padding:3px}
  .val{width:13%;text-align:right;font-weight:bold;color:#0066cc}
  button{margin-top:10px;padding:8px 16px;font-size:14px;border:none;border-radius:6px;background:#222;color:#fff;cursor:pointer}
  #status{font-size:12px;color:#666;margin-top:6px;min-height:16px}
</style>
</head>
<body>
<div class="container">
  <h3 style="margin-top:0">Pyramid Cube Tuner</h3>
  <img id="cam">

  <div class="row">
    <label for="framesize">Frame Size</label>
    <select id="framesize">
      <option value="0">QQVGA (160x120)</option>
      <option value="3" selected>HQVGA (240x176)</option>
      <option value="5">QVGA (320x240)</option>
    </select>
  </div>

  <div class="row">
    <label for="quality">JPEG Quality</label>
    <input type="range" id="quality" min="4" max="63" value="4">
    <span class="val" id="quality_v">4</span>
  </div>

  <div class="row"><label for="vflip">V-Flip</label><input type="checkbox" id="vflip" checked></div>
  <div class="row"><label for="hmirror">H-Mirror</label><input type="checkbox" id="hmirror"></div>
  <div class="row"><label for="awb">Auto White Balance</label><input type="checkbox" id="awb" checked></div>

  <div class="row">
    <label for="wb_mode">WB Mode</label>
    <select id="wb_mode">
      <option value="0" selected>0 - Auto</option>
      <option value="1">1 - Sunny</option>
      <option value="2">2 - Cloudy</option>
      <option value="3">3 - Office</option>
      <option value="4">4 - Home</option>
    </select>
  </div>

  <div class="row"><label for="aec">Auto Exposure (AEC)</label><input type="checkbox" id="aec"></div>
  <div class="row">
    <label for="aec_value">Exposure Value</label>
    <input type="range" id="aec_value" min="0" max="1200" value="946">
    <span class="val" id="aec_value_v">946</span>
  </div>

  <div class="row"><label for="agc">Auto Gain (AGC)</label><input type="checkbox" id="agc"></div>
  <div class="row">
    <label for="agc_gain">Gain Value</label>
    <input type="range" id="agc_gain" min="0" max="30" value="10">
    <span class="val" id="agc_gain_v">10</span>
  </div>

  <button id="resetBtn">Reset to Default</button>
  <div id="status">Ready</div>
</div>

<script>
  const img = document.getElementById('cam');
  const streamUrl = 'http://' + location.hostname + ':81/stream';
  img.src = streamUrl;
  img.onerror = () => setTimeout(() => { img.src = streamUrl + '?t=' + Date.now(); }, 500);

  const statusEl = document.getElementById('status');
  function sendCtrl(key, val) {
    fetch(`/control?var=${key}&val=${val}`)
      .then(r => statusEl.textContent = r.ok ? `Updated: ${key} = ${val}` : `Failed: ${key}`)
      .catch(() => statusEl.textContent = 'Connection error');
  }

  ['quality', 'aec_value', 'agc_gain'].forEach(id => {
    const el = document.getElementById(id), vEl = document.getElementById(id + '_v');
    el.addEventListener('input', () => { vEl.textContent = el.value; });
    el.addEventListener('change', () => sendCtrl(id, el.value));
  });
  ['vflip', 'hmirror', 'awb', 'aec', 'agc'].forEach(id => {
    const el = document.getElementById(id);
    el.addEventListener('change', () => sendCtrl(id, el.checked ? 1 : 0));
  });
  ['framesize', 'wb_mode'].forEach(id => {
    const el = document.getElementById(id);
    el.addEventListener('change', () => sendCtrl(id, el.value));
  });
  document.getElementById('resetBtn').addEventListener('click', () => {
    const defs = { framesize: 3, quality: 4, vflip: 1, hmirror: 0, awb: 1, wb_mode: 0, aec: 0, aec_value: 946, agc: 0, agc_gain: 10 };
    Object.entries(defs).forEach(([k, v]) => {
      const el = document.getElementById(k);
      if (el.type === 'checkbox') el.checked = !!v;
      else { el.value = v; const vEl = document.getElementById(k + '_v'); if (vEl) vEl.textContent = v; }
      sendCtrl(k, v);
    });
  });
</script>
</body>
</html>
)rawliteral";

void applyDefaults(sensor_t* s) {
  s->set_framesize(s, DEF_FRAME_SIZE);
  s->set_quality(s, DEF_JPEG_QUALITY);
  s->set_vflip(s, DEF_VFLIP);
  s->set_hmirror(s, DEF_HMIRROR);
  s->set_whitebal(s, DEF_AWB);
  s->set_wb_mode(s, DEF_WB_MODE);
  s->set_exposure_ctrl(s, DEF_AEC);
  s->set_aec_value(s, DEF_AEC_VALUE);
  s->set_gain_ctrl(s, DEF_AGC);
  s->set_agc_gain(s, DEF_AGC_GAIN);
}

static esp_err_t index_handler(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/html");
  return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t cmd_handler(httpd_req_t* req) {
  char query[128], variable[32], value[32];
  if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
      httpd_query_key_value(query, "var", variable, sizeof(variable)) != ESP_OK ||
      httpd_query_key_value(query, "val", value, sizeof(value)) != ESP_OK) {
    httpd_resp_send_404(req); return ESP_FAIL;
  }
  int val = atoi(value);
  sensor_t* s = esp_camera_sensor_get();
  if (!s) return httpd_resp_send_500(req);

  int res = 0;
  if      (!strcmp(variable, "framesize")) res = s->set_framesize(s, (framesize_t)val);
  else if (!strcmp(variable, "quality"))   res = s->set_quality(s, val);
  else if (!strcmp(variable, "vflip"))     res = s->set_vflip(s, val);
  else if (!strcmp(variable, "hmirror"))   res = s->set_hmirror(s, val);
  else if (!strcmp(variable, "awb"))       res = s->set_whitebal(s, val);
  else if (!strcmp(variable, "wb_mode"))   res = s->set_wb_mode(s, val);
  else if (!strcmp(variable, "aec"))       res = s->set_exposure_ctrl(s, val);
  else if (!strcmp(variable, "aec_value")) res = s->set_aec_value(s, val);
  else if (!strcmp(variable, "agc"))       res = s->set_gain_ctrl(s, val);
  else if (!strcmp(variable, "agc_gain"))  res = s->set_agc_gain(s, val);
  else res = -1;

  if (res) { httpd_resp_send_500(req); return ESP_FAIL; }
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, "OK", HTTPD_RESP_USE_STRLEN);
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
  httpd_uri_t index_uri  = { .uri = "/",        .method = HTTP_GET, .handler = index_handler,  .user_ctx = NULL };
  httpd_uri_t cmd_uri    = { .uri = "/control", .method = HTTP_GET, .handler = cmd_handler,    .user_ctx = NULL };
  httpd_uri_t stream_uri = { .uri = "/stream",  .method = HTTP_GET, .handler = stream_handler, .user_ctx = NULL };
  config.server_port = 80;
  if (httpd_start(&httpd_main, &config) == ESP_OK) {
    httpd_register_uri_handler(httpd_main, &index_uri);
    httpd_register_uri_handler(httpd_main, &cmd_uri);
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
  config.frame_size = FRAMESIZE_QVGA; config.jpeg_quality = DEF_JPEG_QUALITY;
  config.fb_count = psramFound() ? 2 : 1;
  config.fb_location = psramFound() ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  config.grab_mode = psramFound() ? CAMERA_GRAB_LATEST : CAMERA_GRAB_WHEN_EMPTY;
  if (esp_camera_init(&config) != ESP_OK) return false;
  sensor_t* s = esp_camera_sensor_get();
  if (s) applyDefaults(s);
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