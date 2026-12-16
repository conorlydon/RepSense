# Hardware validation · 15 December 2026

ESP32-D0WD revision 1.1, MPU-6050, ESP-IDF 5.5.6. The test image was built from the working tree based on afa5632. Verify the [tested sources](evidence/sources.sha256) from the project root with `sha256sum -c docs/evidence/sources.sha256`. The flashed application SHA-256 was `5f90e479dbc8d0dbdd9e52e05b95f5283a73222dfec4e9ecd055922a3e2605c3`. Rebuilding can change version and build metadata.

## Active bench set

A laptop polled the device over Wi-Fi with acceleration telemetry enabled. The IMU was mounted with X down. These measurements cover an active set with tilt events and zero counted reps. They do not establish physical rep accuracy or Safari behaviour.

| Condition | Seconds | Captured and processed | Hz | Interval µs | Max wake / process / complete µs | LED rises / max µs |
|---|---:|---:|---:|---:|---:|---:|
| [283 status polls](evidence/active/baseline.txt) | 60.094 | 6,003 | 99.894 | 10,000–10,021 | 32 / 729 / 950 | 3 / 755 |
| [249 polls plus two busy clients](evidence/active/load.txt) | 60.084 | 6,002 | 99.894 | 9,997–10,025 | 31 / 736 / 808 | 2 / 757 |
| [Disconnect and rejoin](evidence/active/reconnect.txt) | 63.454 | 6,338 | 99.883 | 9,998–10,024 | 29 / 728 / 796 | 0 / unobserved |

All three windows met the project targets of 95–105 Hz mean, 8–12 ms intervals and under 10 ms through processing. Zero queue overruns, estimated missed periods, late completions, sensor outages or I²C errors occurred in these windows. The load clients received 1,620 matching online replies with zero failures. The third window included 10 seconds of polling, a 25-second disconnected wait, network re-association and 25 seconds of polling. The [calibrated](evidence/active/calibration.txt) and [final](evidence/active/final.txt) snapshots have the same boot ID. Set 1 was still active after reconnect. The bench script stopped it afterwards.

The largest measured LED assertion delay was 757 µs. A zero event count gives no latency observation. Timing starts at ISR execution, so it excludes physical edge-to-ISR delay. Wake ends when the reader takes the notification. Process ends just before step(). Completion includes detection and any GPIO write through gpio_set_level(). The 250 ms tilt qualification is intentional. Only sample-driven transitions enter the LED metrics. Physical light output and power-loss behaviour require separate measurements.

## Recovery and input checks

- The [interrupt test](evidence/active/recovery.txt) disabled data-ready on the MPU. Status went offline and returned online in 0.507 s by laptop observation. The boot ID did not change. This exercises the missing interrupt path. Physical bus removal and a stuck bus were not tested.
- The API rejected an empty object, trailing garbage, negative load and unknown exercise with HTTP 400. Start before calibration, recalibration during a set and interrupt testing during a set returned state errors.
- [Earlier unaligned run](evidence/unaligned/) measured approximately −0.87 g X and +0.43 g Y. Calibration continued to reject the tilted mount. These counters establish that acquisition continued during rejected calibration. They are excluded from the active-set table.
- The desktop tests verify three recovered traces, a different set on reconnect, a changed boot, duplicates and history eviction. A real phone completing and recovering physical reps remains a rehearsal check.

## CPU and memory

| Application task | Priority / core | Trigger | Allocated stack | After normal | After load | After rejoin |
|---|---|---|---:|---:|---:|---:|
| imu | 12 / 1 | Data-ready, nominal 10 ms | 4,096 B | 2% | 2% | 2% |
| reps | 8 / 1 | Sample or 15 ms timeout | 6,144 B | <1% | 1% | 1% |
| httpd | 3 / 0 | HTTP request | 8,192 B | 5% | 15% | 11% |

Raw vTaskGetRunTimeStats() output includes idle and system tasks [after normal polling](evidence/active/cpu1.txt), [after load](evidence/active/cpu2.txt) and [after reconnect](evidence/active/cpu3.txt). These percentages accumulate since boot at approximately 77, 138 and 201 seconds respectively. FreeRTOS reports against elapsed timer time, so two cores can total about 200% before integer rounding. Resetting timing counters does not reset CPU stats.

[Linker report](evidence/size.txt) from idf.py size gives 889,593 B total image, 610,302 B flash code, 159,176 B flash data, 52,640 B static DRAM, 102,763 B IRAM and 56 B RTC slow. The padded 889,712 B application leaves 158,864 B of the 1,048,576 B app partition. Static totals exclude dynamic task stacks, queues and Wi-Fi heap.

## Repeat the measurements

1. Join RepSense. Keep the mounted bar level, calibrate and start a bench set. Issue `curl -X POST http://192.168.4.1/timing` at each window start. POST returns the previous window and resets counters under a lock. GET reads without resetting. Both print a copy to USB.
2. Poll normally for at least 60 seconds. Trigger the LED and return to level. Save `curl http://192.168.4.1/timing` then `curl http://192.168.4.1/cpu`. Repeat under load using `node tests/load.mjs`, which starts its own window and prints the final timing. Leave the phone dashboard open. Snapshot CPU afterwards.
3. Start another window. Disconnect and rejoin during the active set. Confirm the same boot, set, count and recovered sequence. Check that the warning for missing history appears after missing more than 16 reps. Save timing and CPU again.
4. Stop the set and run `node tests/recovery.mjs` separately. The intentional outage belongs outside normal timing windows. Recalibrate afterwards.
5. For accuracy validation, record both pole ends and LED from a fixed camera facing a level baseline. Compare video frame differences divided by frame rate with rep times. Compare signed angle using the marked ends' vertical and horizontal separation after correcting camera roll and image Y direction. Record missed and false counts for complete, paused, shallow, unrack and rack motions.

## Desktop checks

From the repository root with GCC and Node 20 or later:

```sh
gcc -std=c99 -Wall -Wextra -Werror -Ifirmware/main tests/motion_test.c firmware/main/motion.c -lm -o /tmp/repsense-test
node tests/replay.test.mjs /tmp/repsense-test
gcc -std=c99 -Wall -Wextra -Werror -Itests/stub -Ifirmware/main tests/timing_test.c firmware/main/timing.c -o /tmp/repsense-timing
/tmp/repsense-timing
```

The production detector returned 1,390 ms at 0.00° and 4,390 ms at 8.00° for the two synthetic strokes. The test also covers continuous bench and squat motion, curls with and without rotation, four edge orientations, partial strokes, timeouts and stopped movement. The dashboard test uses those traces with simulated HTTP, storage and DOM. See the [7.5-minute rehearsal](demo.md).

The separate timing test uses a mock clock and single-threaded lock stubs to exercise window resets, a completion exactly at 10 ms, missed intervals, overruns and LED transition counts. The hardware runs exercise the actual FreeRTOS locking.
