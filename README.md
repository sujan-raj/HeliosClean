# HeliosClean
AI-based solar panel dust detection and autonomous cleaning system using Raspberry Pi and ESP32.
# HeliosClean™

## Smart Solar Panel Monitoring, Fault Detection & Automated Cleaning System

HeliosClean is an AI-powered solar panel monitoring and automated cleaning prototype combining computer vision, embedded systems, IoT communication, sensor monitoring, and motor control.

The system uses a Raspberry Pi and camera to detect dust on a solar panel. When dust is confirmed through consecutive AI predictions, the Raspberry Pi communicates with an ESP32 over Wi-Fi. The ESP32 then controls the motorized cleaning mechanism.

## System Architecture

Camera
↓
Raspberry Pi
↓
AI Dust Detection
↓
CLEAN / DUSTY
↓
3 Consecutive DUSTY Predictions
↓
HTTP POST /api/clean
↓
ESP32
↓
BTS7960 Motor Driver
↓
Automatic Cleaning Mechanism

## Main Features

- AI-based solar panel dust detection
- Real-time camera monitoring
- MobileNetV2-based classification
- CLEAN / DUSTY detection
- Raspberry Pi to ESP32 Wi-Fi communication
- Automatic cleaning mechanism
- BTS7960 bidirectional motor control
- Dual limit switches
- INA219 voltage/current/power monitoring
- DHT11 temperature and humidity monitoring
- LDR daylight detection
- ESP32 web dashboard
- Emergency stop
- Cleaning cycle counter

## Hardware

- Raspberry Pi
- USB Camera
- ESP32
- BTS7960 Motor Driver
- DC Motor
- INA219
- DHT11
- LDR
- Limit Switches
- Solar Panel
- Automated Cleaning Mechanism

## ESP32 Pin Configuration

| Component | GPIO |
|---|---:|
| BTS7960 RPWM | 25 |
| BTS7960 LPWM | 26 |
| Home Limit Switch | 18 |
| End Limit Switch | 19 |
| LDR | 34 |
| DHT11 | 4 |
| INA219 SDA | 21 |
| INA219 SCL | 22 |

## AI Pipeline

Camera Frame
→ Resize 224 × 224
→ RGB Conversion
→ TensorFlow Model
→ CLEAN / DUSTY
→ 3 Consecutive DUSTY Predictions
→ ESP32 Cleaning Command

## Cleaning Sequence

IDLE
→ OUTBOUND
→ FAR LIMIT SWITCH
→ DEAD-TIME
→ RETURN
→ HOME LIMIT SWITCH
→ CYCLE COMPLETE
→ IDLE

## Communication

The ESP32 creates a local Wi-Fi access point.

ESP32 IP:

192.168.4.1

Cleaning command:

POST /api/clean

## Technologies

### Software
- Python
- TensorFlow / Keras
- OpenCV
- NumPy
- Requests
- Arduino Framework

### Hardware
- Raspberry Pi
- ESP32
- BTS7960
- INA219
- DHT11
- LDR
- Limit Switches
- DC Motor

## Project Objective

The objective of HeliosClean is to detect solar panel contamination using AI and automatically operate a motorized cleaning mechanism while monitoring electrical and environmental parameters.

## Future Improvements

- Rain-aware cleaning
- Improved dust classification
- Solar efficiency estimation
- Remote monitoring
- Cloud telemetry
- Mobile application
- Weather-based cleaning
- Improved mechanical safety
