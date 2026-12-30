import time
import cv2
from ultralytics import YOLO

STREAM_URL = "http://192.168.4.1:81/stream"
MODEL_PATH = "best.pt"
CONF_THRESHOLD = 0.40   # proyojon moto 0.25 - 0.70 korte paro

print("Loading YOLOv8 model...")
model = YOLO(MODEL_PATH)

print(f"Connecting to ESP32-CAM stream: {STREAM_URL}")
cap = cv2.VideoCapture(STREAM_URL)

if not cap.isOpened():
    print("ERROR: Stream open hoyni! ESP32CAM-CUBE hotspot e connect aso kina check koro.")
    exit()

prev_t = time.time()
print("Running! Press 'q' to quit.")

while True:
    ret, frame = cap.read()
    if not ret:
        print("Frame missed, retrying...")
        time.sleep(0.05)
        continue

    # Run YOLOv8 object detection
    results = model.predict(source=frame, imgsz=320, conf=CONF_THRESHOLD, verbose=False)

    # Draw crisp bounding boxes & labels
    annotated = results[0].plot()

    # Calculate FPS
    now = time.time()
    fps = 1.0 / max(now - prev_t, 1e-6)
    prev_t = now

    cv2.putText(annotated, f"FPS: {fps:.1f}", (8, 22),
                cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 255, 0), 2)

    # Scale up 2x for comfortable viewing on PC screen
    display = cv2.resize(annotated, (frame.shape[1] * 2, frame.shape[0] * 2))
    cv2.imshow("ESP32-CAM + YOLOv8 Pyramid Cube", display)

    if cv2.waitKey(1) & 0xFF == ord('q'):
        break

cap.release()
cv2.destroyAllWindows()