# AeroChamber Firmware

Firmware for the ESP32 that reads two BMP280 sensors and serves a mobile-friendly, offline-capable measurement page over its local Wi-Fi access point.

## Structure

```text
firmware/
├── data/                  # assets served by the ESP32 (HTML, CSS, JS)
├── include/               # global definitions and configuration
├── src/
│   ├── comms/             # Wi‑Fi / Bluetooth / network control
│   ├── sensors/           # BMP280 sensor read and aggregation logic
│   ├── web/               # HTTP server and web page
│   ├── config.h           # firmware configuration
│   ├── main.cpp           # entry point
│   └── app.cpp            # system orchestration
├── platformio.ini         # PlatformIO project configuration
└── README.md
```

## Responsibilities

- Read two BMP280 sensors over I2C (addresses `0x76` and `0x77`) at approximately 50 samples per second.
- Keep the latest 500 paired sensor samples in an ESP32 circular buffer, with a sample number and device timestamp for each record (about 10 seconds at the target rate).
- Serve bounded pages of new samples via `/api/sensors`; the browser requests the next page immediately while catching up and polls once per second otherwise.
- Serve the web interface and sensor API from LittleFS on the ESP32.
- Update pressure plots from each new sensor sample without reloading the page.
- Set a differential zero from the current `sensor 1 - sensor 2` reading and apply an additional offset in Pa.
- Record lapses, compare runs, and export pressure/lapse data as CSV or plots as PNG. Lapse data and calibration are stored in the browser on that device.
- Keep all application assets local; no internet access or external chart library is required.

## Build and upload

Run these commands from the `firmware/` directory after connecting the ESP32:

```sh
pio run -t upload
pio run -t uploadfs
```

`upload` flashes the firmware; it does **not** upload the page. `uploadfs` builds and flashes the LittleFS image from `data/`, including `data/index.html`. **Upload both firmware and page together** when the API changes. The page responds with HTTP 503 and a clear deployment hint if `/index.html` is missing. Connect to the `VALVULIX` access point, then open `http://192.168.4.1/` on the mobile device.

The live charts show the last 20 seconds; long lapse plots are downsampled for display only. All received samples remain in browser memory for CSV export until the page is reloaded or closed. Memory use therefore grows during long sessions. Completed lapses and calibration are stored in that browser's local storage, subject to its storage limits; the active lapse is only in memory. Clearing browser storage removes saved runs and calibration. If the browser goes to the background, its timers may be delayed or suspended.

The page shows connection status, known missing samples, an ESP32 restart warning and diagnostics. Missing sections are not joined in the charts; lapses affected by a known gap or restart are marked incomplete. When finishing a lapse, the page waits until it has received samples through the stop time. A second click explicitly saves the received portion as incomplete if the connection does not recover. Export data before reloading the page.

The buffer is in RAM: interruptions longer than the available history can lose data, and an ESP32 reset loses its history. A restart is detected, but the number of samples lost across it is unknown. The buffer does not protect against a browser reload, loss of power, or prolonged disconnection. Dates are estimates based on the browser clock and the ESP32 uptime, not synchronized measurements of wall-clock time.

## Sensor API

`GET /api/sensors` starts at the oldest available sample. Subsequent requests use `GET /api/sensors?session=<id>&after=<sampleNumber>`. Both parameters must be supplied together. The server returns at most 50 records in oldest-to-newest order:

- `session`: random identifier generated at ESP32 boot. `sessionChanged` indicates that the supplied identifier belongs to another boot; in that case the server returns the oldest available records of the new session.
- `samples`: records with `sampleNumber`, `timestampMs`, `pressure1Pa`, `temperature1C`, `pressure2Pa`, `temperature2C`, `valid1` and `valid2`.
- `lost`: number of samples overwritten between `after` and the oldest returned record, when the session is unchanged. `hasMore` indicates whether another page was available at the time of the snapshot.
- `oldest` and `newest`: bounds of the available history when it is nonempty. `uptimeMs` is the ESP32 uptime at response generation.
- `overwritten`: total number of history records overwritten since boot, not necessarily records lost by this client. `freeHeap`, `minFreeHeap` and `clients` are diagnostic values.

Each client keeps its own cursor. Sequence numbers and uptime wrap at 32 bits; cursor comparisons assume a client is not more than half the sequence space behind. Malformed or future cursors return HTTP 400. ESP32 boot logs include the reset reason, session identifier and buffer size.

## Validation

From the repository root, run the host-side protocol tests and the firmware build:

```sh
g++ -std=c++11 -Wall -Wextra -Werror firmware/test/test_sample_history.cpp -o /tmp/aerochamber-history-test
/tmp/aerochamber-history-test
node firmware/test/test_web.js
pio run -d firmware
```

These tests do not replace testing with a powered ESP32 and a phone: verify reconnects both shorter and longer than the buffer window, ESP32 resets, backgrounding the browser, storage exhaustion, and a long recording at the intended sampling rate. Inspect the serial reset reason and heap diagnostics if communication fails.

## Conceptual flow

```text
BMP280 -> Sensor Manager -> Web API -> Browser
                              |          |
                              |          +--> Live charts / differential correction
                              |          +--> Locally stored lapses / CSV / PNG
                              +--> ESP32 access point
```
