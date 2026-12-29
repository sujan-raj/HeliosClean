"""
================================================================================
SOLAR PANEL LIVE DUST DETECTION & AUTONOMOUS CLEANING INTEGRATION
================================================================================
- Model: models/solar_dust_final.keras (MobileNetV2, 224x224 RGB)
- Working baseline: scripts/live_final.py (UNTOUCHED)
- Trigger: HTTP POST http://192.168.4.1/api/clean
- Streak confirmation: 3 consecutive DUSTY predictions before triggering
- Cooldown: 25 seconds for outbound + pause + return traversal
- Auto-reconnect: recovers automatically if /dev/video0 drops momentarily
================================================================================
"""

import cv2
import tensorflow as tf
from pathlib import Path
import threading
import time
import requests

# ============================================================
# PATHS & CONFIGURATION
# ============================================================

PROJECT_DIR = Path(__file__).resolve().parent.parent
MODEL_PATH = PROJECT_DIR / "models" / "solar_dust_final.keras"

IMG_SIZE = (224, 224)

# ESP32 Trigger Settings
ESP32_HOSTS = ["192.168.4.1"]
CLEAN_ENDPOINT_PATH = "/api/clean"

# Safety Parameters
DUST_CONFIRMATION_STREAK = 3       # Consecutive DUSTY detections before firing cleaner
COOLDOWN_PERIOD_SECONDS = 25.0     # Time for wiper outbound + pause + return travel

# ============================================================
# LOAD MODEL
# ============================================================

print("=" * 65)
print("SOLAR PANEL LIVE DUST DETECTION & AUTONOMOUS WIPER ENGINE")
print("=" * 65)

print("\nLoading validated model:", MODEL_PATH.name)
model = tf.keras.models.load_model(MODEL_PATH)
print("Model loaded successfully!")

# ============================================================
# OPEN USB CAMERA
# ============================================================

def open_camera():
    c = cv2.VideoCapture("/dev/video0")
    c.set(cv2.CAP_PROP_FRAME_WIDTH, 640)
    c.set(cv2.CAP_PROP_FRAME_HEIGHT, 480)
    c.set(cv2.CAP_PROP_BUFFERSIZE, 1)
    return c

cap = open_camera()

if not cap.isOpened():
    print("ERROR: Camera /dev/video0 could not be opened.")
    exit()

# ============================================================
# SHARED STATE
# ============================================================

latest_frame = None

result = "STARTING"
confidence = 0.0
raw_prediction = 0.0

dusty_streak_count = 0
last_cleaning_timestamp = 0.0
wiper_in_motion = False
wiper_status_msg = "IDLE (WAITING)"

running = True

# ============================================================
# HARDWARE TRIGGER FUNCTION (NON-BLOCKING)
# ============================================================

def trigger_esp32_async():
    """Sends HTTP POST to ESP32 /api/clean to start a cleaning cycle."""
    global wiper_in_motion, wiper_status_msg, last_cleaning_timestamp

    wiper_in_motion = True
    last_cleaning_timestamp = time.time()
    wiper_status_msg = "TRIGGERING ESP32..."
    print("\n>>> [CLEANING TRIGGER] Requesting ESP32 carriage traversal...")

    success = False
    for host in ESP32_HOSTS:
        url = f"http://{host}{CLEAN_ENDPOINT_PATH}"
        try:
            res = requests.post(url, timeout=1.5)
            if res.status_code == 200:
                print(f">>> [CLEANING SUCCESS] ESP32 ({host}) acknowledged: {res.text.strip()}")
                wiper_status_msg = "WIPER TRAVELING..."
                success = True
                break
        except Exception:
            continue

    if not success:
        print(">>> [NOTICE] ESP32 not reached over Wi-Fi. (Will retry on next confirmed dirty frame)")
        wiper_status_msg = "ESP32 OFFLINE (CHECK WI-FI)"

    # Wait for physical traversal cooldown
    time.sleep(COOLDOWN_PERIOD_SECONDS)
    wiper_in_motion = False
    wiper_status_msg = "IDLE (CLEANING COMPLETED)"
    print(">>> [WIPER READY] Carriage returned to home position. Ready for next cycle.\n")

# ============================================================
# AI DETECTION THREAD
# ============================================================

def ai_detection():
    global latest_frame, result, confidence, raw_prediction, running
    global dusty_streak_count, wiper_in_motion, wiper_status_msg

    while running:
        if latest_frame is None:
            time.sleep(0.01)
            continue

        frame = latest_frame.copy()

        # Resize for model (exact 224x224 RGB float32 pipeline)
        image = cv2.resize(frame, IMG_SIZE)
        image = cv2.cvtColor(image, cv2.COLOR_BGR2RGB)
        image = image.astype("float32")
        image = tf.expand_dims(image, axis=0)

        # AI prediction
        prediction = float(model.predict(image, verbose=0)[0][0])
        raw_prediction = prediction

        # Classification
        if prediction >= 0.5:
            result = "DUSTY"
            confidence = prediction * 100
            dusty_streak_count += 1
        else:
            result = "CLEAN"
            confidence = (1 - prediction) * 100
            dusty_streak_count = 0

        # Trigger cleaning carriage when DUSTY confirmed & not in cooldown
        if dusty_streak_count >= DUST_CONFIRMATION_STREAK and not wiper_in_motion:
            dusty_streak_count = 0
            trigger_thread = threading.Thread(target=trigger_esp32_async, daemon=True)
            trigger_thread.start()

        time.sleep(0.25)

# Start AI thread
ai_thread = threading.Thread(target=ai_detection, daemon=True)
ai_thread.start()

print("\nCamera and AI engine running.")
print("Monitoring solar panel surface continuously.")
print("Press Q to quit.\n")

# ============================================================
# LIVE CAMERA DISPLAY LOOP
# ============================================================

while True:
    ret, frame = cap.read()
    if not ret:
        print("WARNING: Frame drop, reconnecting camera...")
        cap.release()
        time.sleep(1)
        cap = open_camera()
        continue

    latest_frame = frame

    # Telemetry Display Overlay
    cv2.rectangle(frame, (10, 10), (460, 140), (0, 0, 0), -1)

    status_color = (0, 0, 255) if result == "DUSTY" else (0, 255, 0)
    cv2.putText(frame, f"STATUS: {result}", (20, 42),
                cv2.FONT_HERSHEY_SIMPLEX, 0.9, status_color, 2)

    cv2.putText(frame, f"CONFIDENCE: {confidence:.1f}%", (20, 72),
                cv2.FONT_HERSHEY_SIMPLEX, 0.65, (255, 255, 255), 2)

    cv2.putText(frame, f"RAW: {raw_prediction:.3f} | Streak: {dusty_streak_count}/{DUST_CONFIRMATION_STREAK}",
                (20, 100), cv2.FONT_HERSHEY_SIMPLEX, 0.55, (200, 200, 200), 1)

    cv2.putText(frame, f"MECHANISM: {wiper_status_msg}", (20, 126),
                cv2.FONT_HERSHEY_SIMPLEX, 0.55, (0, 255, 255), 1)

    cv2.imshow("Solar Panel AI - Clean & Wiper Engine", frame)

    key = cv2.waitKey(1) & 0xFF
    if key == ord("q"):
        break

# ============================================================
# SHUTDOWN
# ============================================================

running = False
cap.release()
cv2.destroyAllWindows()
print("\nCamera stopped. Program finished.")
