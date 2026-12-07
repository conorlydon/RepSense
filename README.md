# RepSense

RepSense measures bench-press repetitions on a training pole or unloaded bar. An MPU-6050 on a FireBeetle ESP32 drives local LED feedback. Safari compares two signed tilt traces from the user's own sets on one elapsed-time axis. Reference sets stay on the phone.

**Submission:** include the configured repository link on the opening interview slide and in the submission. Confirm lecturer access before handing it in. [Team GitHub repository](https://github.com/conorlydon/RepSense). The supplied five-page [CS4447 draft brief](docs/CS4447%20Embedded%20Project%20Spec.pdf) leaves the submission date TBD.

## Wire and mount

| GY-521 | DFR0478 V4.0 |
|---|---|
| VCC, GND | 3V3, GND |
| SDA, SCL | GPIO21, GPIO22 |
| INT | D4 / GPIO27, rising edge |
| AD0 | GND for 0x68 |

GPIO numbers in `firmware/main/board.h` are ESP32 numbers. LED1 is the software-controlled D9 / GPIO2 user LED. LED2 is the charge indicator. For an external indicator change LED_PIN to GPIO26 (D3), connect GPIO26 through 330 Ω to the LED anode and the cathode to GND. Inspect the board markings before powering it. [DFRobot pin table](https://wiki.dfrobot.com/dfr0478/) · [DFR0478 V4.0 schematic](https://dfimg.dfrobot.com/wiki/19339/DFR0478_firebeetle-esp32-board_schematics_V4.0.pdf)

Mount the IMU rigidly in a case secured with the 25 mm cinch strap. Mark the mount position and rotational orientation. Align +X along the shaft toward the lifter's right and +Z upward with the bar level. The case and jumpers must move as one with the shaft. Check that raising the right end increases plotted angle before enabling direction labels. Recalibrate after remounting. Use USB data and power for development and demonstrations. Before using the charger with the EEMB LP562438 3.7 V 500 mAh LiPo, confirm the actual connector polarity and that the board's charge current is within the cell manufacturer's allowed range.

## Build and connect

Install ESP-IDF 5.5.6 with ESP32 target tools and open its activated terminal. From the repository root run the following, replacing COM7 with the verified USB serial port. When using the two submission ZIPs, extract both into the same empty directory so firmware and host are siblings.

```sh
idf.py -C firmware set-target esp32
idf.py -C firmware build
idf.py -C firmware -p COM7 flash monitor
idf.py -C firmware size
```

With a USB data cable connected, join **RepSense** in iPhone Wi-Fi settings using **repsense-demo**. Stay connected when iOS reports no internet. Open **http://192.168.4.1/** in Safari. The firmware embeds the page at build time. Refresh and saved references work at the same origin. Use ordinary browsing for persistent storage.

Calibrate while still and level for at least one second. Wait for “Calibrated · ready”. Unrack, hold at the top, enter kg and start. Hold still for 0.4 s before each descent. Stop before re-racking. A second person can operate the phone. Save the stopped reference set before starting the next. Select reps independently below Current set and Replay overlay.

## Capture and control

| Task | Priority | Core | Trigger | Allocated stack |
|---|---:|---:|---|---:|
| imu | 12 | 1 | MPU data-ready edge, nominal 10 ms | 4096 B |
| reps | 8 | 1 | Sample queue, 15 ms command-service timeout | 6144 B |
| HTTP server (host) | 3 | 0 | HTTP request | 8192 B |

Only the reader touches the sensor after setup. It probes the address and checks WHO_AM_I before enabling interrupt acquisition. DLPF setting 3 and divider 9 give 1 kHz / 10 = 100 Hz. The ISR gives a counting task notification and requests a context switch. The task timestamps with esp_timer_get_time, reads one 14-byte burst with an 8 ms timeout, and counts coalesced edges or inferred missed periods. The sensor has one latest register image in this mode. The 24-slot sample queue drops the newest sample on overflow. A gap over 30 ms discards the current candidate.

The processing task owns calibration, set state and the last 16 completed reps. Calibration averages gyro offset, apparent gravity and level angle over 100 consecutive acceptable samples. A complementary filter integrates Y gyro and corrects toward accelerometer pitch. Assuming mainly vertical motion, the detector integrates acceleration magnitude minus calibrated gravity over one candidate. States are waiting at top, descending and returning. The depth proxy must exceed 0.12 m before upward reversal. Completion requires recovery to within 20% of the starting depth and low speed and acceleration. A paused bottom can resume within the 12 s candidate window. Starting after unrack and stopping before rack provides explicit set boundaries. Thresholds live in motion.h and motion.c. Integration drift, rotation about the shaft, sideways motion, soft straps, shallow presses and continuous touch-and-go reps can cause miscounts. Camera validation is essential before interpreting a real set.

The processing task sets the LED for 150 ms on completion or while absolute tilt exceeds 5° for 250 ms. This sensor-to-actuator loop is the real-time control output. It runs above host priority and the capture task runs above it. Host copies one bounded response before serializing on core 0. Four command slots reject excess work with HTTP 503. The single reply slot overwrites a stale response. The serialized HTTP handler matches an internal ticket and echoes the client's ID. History evicts oldest first. A new set clears the preceding set, power loss clears device history.

## Local JSON protocol

POST /api with application/json and an integer id (1 through 2147483647). Commands are `{"id":1,"op":"calibrate"}`, `{"id":2,"op":"start","kg":20}`, `{"id":3,"op":"stop"}` and `{"id":4,"op":"status","after":0}`. Send the last accepted rep sequence as after. Each response includes id, boot, set, count, kg, active, ready, cal, gap and error. State flags are 0/1. A calibration acknowledgement means collection began. Wait for ready. A command-state error appears in error. HTTP 400 means malformed input. After timeout or 503, poll state before issuing another command.

Status includes at most one next rep with seq, ms, peak absolute tilt, low/high signed excursions from level (degrees), and trace pairs [elapsed ms, degrees] sampled about every 100 ms plus the endpoint. Poll until the cursor equals count. A changed (boot,set) starts a new cursor at zero. If evicted data precedes the returned sequence, gap is set. Safari reports the missing range and prevents saving an incomplete reference. References are browser-local and their selection does not consume radio bandwidth. All graph points retain their actual times and both series share the same angle scale.

## Verification and interview

See [bench procedure, evidence checklist and slide outline](docs/validation.md). Source entry points are [acquisition and queues](firmware/main/main.c), [portable detector](firmware/main/motion.c), [device host](firmware/main/host.c) and [Safari app](host/index.html). The MVP reports shaft angle and tempo. A single bar-mounted IMU cannot assess full-body technique, prescribe a load or reconstruct an exact 3D path.
