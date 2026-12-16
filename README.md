# RepSense

RepSense counts bench press, back squat and bicep curl reps on a training pole or unloaded bar. An MPU-6050 on a FireBeetle ESP32 drives local LED feedback. Safari compares two signed tilt traces from the user's own sets on one elapsed-time axis. Reference sets stay on the phone.

**Submission:** include the configured repository link on the opening interview slide and in the submission. Confirm lecturer access before handing it in. [Team GitHub repository](https://github.com/conorlydon/RepSense). The supplied five-page [CS4447 draft brief](docs/CS4447%20Embedded%20Project%20Spec.pdf) leaves the submission date TBD.

## Wire and mount

| GY-521 | DFR0478 V4.0 |
|---|---|
| VCC, GND | 3V3, GND |
| SDA, SCL | GPIO21, GPIO22 |
| INT | D4 / GPIO27, rising edge |
| AD0 | GND for 0x68 |

GPIO numbers in `firmware/main/board.h` are ESP32 numbers. LED1 is the software-controlled D9 / GPIO2 user LED. LED2 is the charge indicator. For an external indicator change LED_PIN to GPIO26 (D3), connect GPIO26 through 330 Ω to the LED anode and the cathode to GND. Inspect the board markings before powering it. [DFRobot pin table](https://wiki.dfrobot.com/dfr0478/) · [DFR0478 V4.0 schematic](https://dfimg.dfrobot.com/wiki/19339/DFR0478_firebeetle-esp32-board_schematics_V4.0.pdf)

Mount the IMU rigidly in a case secured with the 25 mm cinch strap. Mark the mount position and rotational orientation. With the bar level, the GY-521 can stand on any edge or lie flat with +Z up. Calibration detects the vertical axis and keeps it fixed until recalibration. The dashboard shows raw sensor axes. Check the readings while still.

| Axis reading near +1 g or −1 g | Arrow to point along the shaft toward the lifter's right |
|---|---|
| Y | +X |
| X | +Y |
| Z (+1 g only) | +X |

The other two readings should be near zero. The case and jumpers must move as one with the shaft. Check that raising the right end increases plotted angle before enabling direction labels. Recalibrate after remounting. Use USB data and power for development and demonstrations. Before using the charger with the EEMB LP562438 3.7 V 500 mAh LiPo, confirm the actual connector polarity and that the board's charge current is within the cell manufacturer's allowed range.

## Build and connect

Install ESP-IDF 5.5.6 with ESP32 target tools and open its activated terminal. From the repository root run the following, replacing /dev/ttyUSB0 with the verified USB serial port. When using the two submission ZIPs, extract both into the same directory so firmware and host are siblings. The firmware archive also includes the identical host page for standalone builds.

```sh
idf.py -C firmware set-target esp32
idf.py -C firmware build
idf.py -C firmware -p /dev/ttyUSB0 flash monitor
idf.py -C firmware size
```

With a USB data cable connected, join **RepSense** in iPhone Wi-Fi settings using **repsense-demo**. Stay connected when iOS reports no internet. Open **http://192.168.4.1/** in Safari. The firmware embeds the page at build time. Refresh and saved references work at the same origin. Use ordinary browsing for persistent storage.

Calibrate while still and level for at least one second. Wait for “Calibrated · ready”, select the exercise and enter kg. Start bench press and back squat at the top after unracking. Start bicep curl with the bar lowered. After tapping Start set, hold still for 0.4 s before the first movement. The live counter advances when the bar returns to its starting position. Set controls show the current phase, and rep history shows each received rep’s duration and peak tilt. Stop before racking or setting the bar down. A second person can operate the phone. Save the stopped set before starting the next. Saved references include the exercise name.

## Capture and control

| Task | Priority | Core | Trigger | Allocated stack |
|---|---:|---:|---|---:|
| imu | 12 | 1 | MPU data-ready edge, nominal 10 ms | 4096 B |
| reps | 8 | 1 | Sample queue, 15 ms command-service timeout | 6144 B |
| HTTP server (host) | 3 | 0 | HTTP request | 8192 B |

Only the reader touches the sensor after setup. It probes the address and checks WHO_AM_I before enabling interrupt acquisition. DLPF setting 3 and divider 9 give 1 kHz / 10 = 100 Hz. The ISR sends the low 32 bits of the microsecond timestamp using xTaskNotifyFromISR with overwrite and requests a context switch when needed. The reader reconstructs the edge time from the unsigned elapsed time, reads one 14-byte burst with an 8 ms timeout and estimates missed periods from the spacing of successful edges. The sensor has one latest register image in this mode. The 24-slot sample queue drops the newest sample on overflow. A gap over 30 ms discards the current candidate.

The processing task owns calibration, set state and the last 16 completed reps. Calibration averages gyro offsets, apparent gravity and level angle over 100 consecutive acceptable samples. A complementary filter integrates the bar-frame Y gyro and corrects toward accelerometer pitch. The detector refreshes its acceleration baseline during the initial hold and integrates acceleration relative to that baseline. Bench press uses acceleration magnitude. Back squat and bicep curl project acceleration along an estimate of vertical tracked by the gyroscope. Bench and squat start down, while curl starts up. For acceleration-based detection, estimated minimum travel is 12 cm for bench, 16 cm for squat and 10 cm for curl. Completion requires returning within 20% of the estimated travel from the starting position and either settling or reversing there. Curl can also start at 6° of rotation from its initial pose. After at least 25° of rotation, a 7° decrease from the peak confirms the turn, and the rep counts within 8° of its starting angle. Angular tracking also responds if the bar is rotated in place. After a count, the detector keeps tracking motion but ignores any further return within 1.5 seconds. A paused rep can resume within the 12 s candidate window. Integration drift, loose mounting and irregular movement can cause miscounts. Camera validation is essential before interpreting a real set.

The processing task sets the LED for 150 ms on completion or while absolute tilt reaches at least 5° for 250 ms. This sensor-to-actuator loop is the real-time control output. It runs above host priority and the capture task runs above it. Host copies one bounded response before serializing on core 0. Four command slots reject excess work with HTTP 503. The single reply slot overwrites a stale response. The serialized HTTP handler matches an internal ticket and echoes the client's ID. History evicts oldest first. A new set clears the preceding set, power loss clears device history.

## Local JSON protocol

POST /api with application/json and an integer id (1 through 2147483647). Commands are `{"id":1,"op":"calibrate"}`, `{"id":2,"op":"start","kg":20,"exercise":"curl"}`, `{"id":3,"op":"stop"}` and `{"id":4,"op":"status","after":0}`. Exercise is `bench`, `squat` or `curl` and defaults to `bench` on start when omitted. Send the last accepted rep sequence as after. Responses include the current set’s exercise. State flags are 0/1. While recording, phase is 0 for waiting at the starting position, 1 for moving away and 2 for returning. Tilt is signed degrees relative to the calibrated position and is usable when online and ready are both set. A calibration acknowledgement means collection began. Wait for ready. A command-state error appears in error. HTTP 400 means malformed input. After timeout or 503, poll state before issuing another command.

Status includes at most one next rep with seq, ms, peak absolute tilt, low/high signed excursions from level (degrees), and trace pairs [elapsed ms, degrees] sampled about every 100 ms plus the endpoint. Poll until the cursor equals count. A changed (boot,set) starts a new cursor at zero. If evicted data precedes the returned sequence, gap is set. Safari reports the missing range and prevents saving an incomplete reference. References are browser-local and their selection does not consume radio bandwidth. All graph points retain their actual times and both series share the same angle scale.

Include `accelAfter` (0 initially, then the last `accel.seq`) to receive the latest X/Y/Z readings in g, detector diagnostics and up to 32 newer chart samples as `[ms since boot, x, y, z]` in milligravity. The dashboard plots readings at approximately 25 Hz, while the detector continues to process at 100 Hz. The accelerometer chart includes gravity. Net acceleration is the exercise’s acceleration signal relative to the resting baseline, and estimated travel is an integration proxy. For backward compatibility the diagnostic fields `depth` and `toTop` describe excursion and remaining distance toward the starting position in every exercise. In curl mode, `accel.curl` reports angle from the starting pose, the running peak, whether the detector is using the angle and its angle thresholds. A missed-attempt message describes the last candidate that ended without a count. Before a candidate starts, the panel shows what the detector is waiting for.

## Fault recovery and demonstrations

The acquisition task on core 1 outranks processing because the next sensor update replaces the register image. Processing owns the detector and must finish before the next 10 ms period. HTTP, Wi-Fi and the lwIP TCP/IP task use core 0 in a fresh build with the supplied defaults. This separates CPU demand while queues still need bounded access across cores.

- **Wi-Fi.** Leave a set running and disconnect the phone. Rejoin RepSense and return to the same tab. Polling retries after 0.4, 0.8, 1.6 and then 3 seconds. The recovery message counts retrieved traces. On a changed set or boot the dashboard fetches history again from zero. A missing range prevents saving an incomplete set.
- **Sensor.** A 50 ms notification timeout or failed read takes the IMU offline. The reader retries configuration after 250 ms, doubling to a 2 s cap. A lost sensor stops the set and clears calibration. Save completed traces before starting a new set. Open Sensor recovery test while stopped or run `node tests/recovery.mjs` to send `{"id":5,"op":"testInterrupt"}`. This disables MPU data-ready until normal recovery reconfigures it. The lifetime `outages` counter reveals brief interruptions between polls.
- **Serial.** USB logging is optional during operation. Closing the terminal leaves the control path running. Keep power connected. A reboot changes the boot ID and clears device history.
- **Load.** Join the laptop to the AP and run `node tests/load.mjs` alongside phone polling. This starts a new timing window and issues parallel requests for 60 s. Read `/timing` for JSON and `/cpu` for cumulative FreeRTOS statistics.

## Verification and interview

See [hardware results and repeatable tests](docs/validation.md). See the [timed rehearsal and design questions](docs/demo.md). Source entry points are [acquisition and queues](firmware/main/main.c), [portable detector](firmware/main/motion.c), [device host](firmware/main/host.c) and [Safari app](host/index.html). The MVP reports shaft angle and tempo. A single bar-mounted IMU cannot assess full-body technique, prescribe a load or reconstruct an exact 3D path.
