# DeskBuddy ESP32 firmware

ESP-IDF firmware for the DeskBuddy device. It reads sensors and audio, animates the display, connects to the Render WebSocket backend over WSS, and plays the returned audio. The bundled server uses separate Gemini chat and audio API keys.

This project is flashed to an ESP32 with ESP-IDF; Render does not run ESP32 firmware. Update `main/app.h` with the deployed `wss://` backend URL and matching `DEVICE_TOKEN` before flashing.
