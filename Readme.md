# 🦯 Smart Multi-Sensor Safety Stick (IoT-Based Fall & Hazard Detection)

### 👥 Team Members
- **K Senthur Kumaran** – 22BCT0030  
- **Rishiraam G** – 22BCT0082  
- **Shrihari T** – 22BCT0132  
- **Hiritish Chidambaram** – 22BCT0209  
- **Aditya Narayan** – 22BCT0253  
- **Rahul S** – 22BCT0292  

**Institution:** Vellore Institute of Technology, Vellore  
**Department:** Computer Science and Engineering (IoT Specialization)

---

## 🧠 Overview
The **Smart Multi-Sensor Safety Stick** is an IoT-based assistive device designed for **elderly and physically challenged individuals**.  
It detects **falls**, **obstacles**, and **wet surfaces**, providing **real-time alerts** locally (via buzzer) and remotely (via MQTT and SMS through Node-RED).

This project focuses on enhancing safety, independence, and responsiveness through a combination of **embedded sensors**, **ESP32 microcontroller**, and **IoT communication**.

---

## 🎯 Objectives
- Detect falls using the **MPU6050 accelerometer**.  
- Identify nearby obstacles using an **ultrasonic sensor**.  
- Detect slippery or wet surfaces using a **water sensor**.  
- Provide **instant local alerts** via buzzer.  
- Enable **IoT-based remote notifications** using MQTT and Node-RED.  

---

## ⚙️ System Architecture

Input Sensors → ESP32 Microcontroller → Output Modules
**Sensors Used:**
- **MPU6050** – Detects free-fall and impact (fall detection).  
- **Ultrasonic Sensor** – Measures distance to obstacles.  
- **Water Sensor** – Detects moisture on the walking path.  

**Outputs:**
- **Buzzer** – Provides local audible alert.  
- **Wi-Fi (MQTT)** – Sends real-time event data to Node-RED for remote alerts.

The ESP32 continuously processes sensor readings and publishes data to MQTT topics. Node-RED receives the data, analyzes events, and sends SMS alerts via **Twilio** when a fall is detected.

---

## 🛰️ IoT Workflow (ESP32 → MQTT → Node-RED → Twilio)
1. **ESP32** publishes events to topics:
   - `home/falldetector/esp32_01/event`
   - `home/falldetector/esp32_01/status`
2. **Node-RED** subscribes to these MQTT topics.  
3. When a fall (`fall == true`) is detected:
   - The flow parses JSON data.
   - It triggers an **SMS notification** to the caregiver using **Twilio**.
4. Includes **rate limiting** (max 1 alert every 10 minutes) to avoid spam.

---

## 🧩 Node-RED Flow Summary

ESP32 Fall Events → Parse JSON → RBE Node → Switch (fall == true?)
→ Delay Node (Rate Limit) → Format SMS → Twilio Out


### Flow Components:
- **RBE (Report by Exception):** Detects state changes in fall data.  
- **Switch Node:** Filters messages where `fall == true`.  
- **Delay Node:** Restricts repeated messages within 10 minutes.  
- **Twilio Node:** Sends formatted SMS alert to caregiver.

---

## 💡 Example MQTT Event Payload
```json
{
  "device": "esp32_01",
  "fall": true,
  "accel": 21.4,
  "dist": 4.6,
  "water": 890,
  "ms": 154389
}
