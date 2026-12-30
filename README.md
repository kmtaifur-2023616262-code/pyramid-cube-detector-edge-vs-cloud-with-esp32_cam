# Pyramid Cube Detector: Edge AI (FOMO) vs Cloud/PC (YOLOv8)

A complete end-to-end Object Detection project built with **ESP32-CAM (OV3660)** comparing **on-device TinyML (Edge Impulse FOMO)** against **real-time PC/GPU Computer Vision (YOLOv8n)** using the exact same custom dataset.

---

## Project Architecture

This repository contains **two complete approaches** on the same dataset:

1. **Approach A — Pure Edge AI (`edge-ai-esp32/`):**
   - Runs **Edge Impulse FOMO (`MobileNetV2 0.35`, quantized `int8`)** directly inside the ESP32-CAM (`96x96 RGB`).
   - Includes custom live browser camera parameter tuner (`HQVGA 240x176`, manual exposure/gain), `Spacebar` dataset capture tool, and a bounds-safe custom `resize_rgb888()` function to prevent PSRAM heap corruption.
2. **Approach B — PC / Colab YOLOv8 (`python-yolov8/`):**
   - Converts exported Edge Impulse JSON annotations (`info.labels`) into normalized YOLO format.
   - Trains **YOLOv8n** on a free Google Colab T4 GPU (`best.pt`, `6.5 MB`).
   - Streams low-latency SoftAP video from ESP32-CAM (`http://192.168.4.1:81/stream`) to a Python OpenCV + YOLOv8 detector running at **~13.4 FPS** with live bounding boxes.

---

## Hardware & Tuned Camera Parameters

- **Board:** AI-Thinker ESP32-CAM + `ESP32-CAM-MB` programmer
- **Camera Sensor:** `OV3660` (PID `0x3660`)
- **Tuned Settings:**
  - Resolution: `FRAMESIZE_HQVGA` (`240x176`)
  - JPEG Quality: `4` (capture) / `6–10` (streaming & inference)
  - `vflip`: `1`, `hmirror`: `0`
  - Auto White Balance: `1` (`wb_mode = 0`)
  - Manual Exposure: `aec = 0`, `aec_value = 946`
  - Manual Gain: `agc = 0`, `agc_gain = 10`

---

## Dataset Summary

- **Total Images:** `182` (captured directly from ESP32-CAM using `Spacebar` tool)
- **Split:** `146` Training (`80%`) / `36` Validation-Test (`20%`)
- **Objects Labeled:** `122` bounding boxes (`pyramid_cube`) + `60` empty background frames (to reduce false positives)

---

## Benchmark Comparison (Same 182-Image Dataset)

| Metric | Approach A: Edge Impulse FOMO (`int8`, `96x96`) | Approach B: YOLOv8n (`imgsz=320`, `best.pt`) |
|---|---|---|
| **Precision** | `0.74` (`74.0%`) | **`0.958` (`95.8%`)** |
| **Recall** | `0.88` (`88.0%`) | **`0.949` (`94.9%`)** |
| **mAP50 / F1** | F1: `0.81` | **mAP50: `0.937` (`93.7%`)** |
| **Model Size** | `81.3 KB` Flash (`122.9 KB` RAM) | `6.5 MB` (`best.pt`) |
| **Inference Speed** | `~979 ms` on ESP32 | **`~13.4 FPS`** live on PC CPU |
| **Where It Runs** | 100% Offline on ESP32-CAM | ESP32-CAM SoftAP -> PC Python |

---

## Key Engineering Lessons Learned

1. **PSRAM Buffer Overflow Fix (Edge Impulse):**
   `ei::image::processing::crop_and_interpolate_rgb888()` caused PSRAM TLSF heap corruption (`StoreProhibited` / `block_trim_free`) when resizing `240x176` to `96x96`. Replacing it with a strict bounds-checked `resize_rgb888()` Squash resizer fixed the crash completely.
2. **Data Diversity & Lighting:**
   On small `96x96` TinyML models, background and color shifts strongly affect confidence. Adding empty background frames and using YOLOv8's built-in HSV/Mosaic augmentation dramatically improved generalization (`93.7% mAP50`).

---

## How to Run

### Approach A: Pure Edge AI on ESP32-CAM
1. Install your exported Edge Impulse Arduino library (`.zip`) via **Sketch -> Include Library -> Add .ZIP Library...** in Arduino IDE.
2. Open `edge-ai-esp32/03_fomo_serial_safe.ino`.
3. Set Arduino IDE **Tools**:
   - **Board:** `AI Thinker ESP32-CAM`
   - **PSRAM:** `Enabled`
   - **Partition Scheme:** `Huge APP (3MB No OTA/1MB SPIFFS)`
4. Upload and open **Serial Monitor (`115200` baud)** to see live detections.

### Approach B: Live YOLOv8 on PC (13.4 FPS)
1. Flash `python-yolov8/esp32_stream_for_yolo.ino` to ESP32-CAM.
2. Install Python dependencies:
   ```bash
   pip install -r python-yolov8/requirements.txt
   ```
3. Connect your PC to the ESP32-CAM hotspot (`ESP32CAM-CUBE`, password `12345678`).
4. Run the live detector:
   ```bash
   cd python-yolov8
   python live_detect.py
   ```
5. Press **`q`** to quit.
