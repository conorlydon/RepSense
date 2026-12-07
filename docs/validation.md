# Bench procedure and evidence

## Targets defined for the hardware trial

Collect at least 60 s per condition. Target mean 95–105 Hz, sample interval 8–12 ms, acquisition timestamp to processing under 10 ms and decision sample to electrical LED change under 10 ms, in addition to the intentional 250 ms sustained-tilt qualification. Target zero queue overruns, estimated missed periods, I²C errors and processing deadlines exceeded. The software LED timer measures through gpio_set_level. An optical or logic-analyser measurement can check physical response.

Start USB monitor. Visit /timing at the start and end of each run from a laptop on the AP. The USB line gives interval extrema and cumulative maxima and counters since boot. Rate uses the window since the previous snapshot, so discard the first rate. For independent worst-case values restart between conditions. A missing INT stops successful sample production and appears as an offline sensor in status. Verify missing-device behaviour by powering down, disconnecting the IMU, rebooting, and requesting start. Repeat with INT disconnected.

| Condition | Hz / interval min–max | Max process / LED µs | Overrun / missed / late / I²C |
|---|---|---|---|
| Safari polling, level and tilted reps | pending | pending | pending |
| Safari plus repeated API requests | pending | pending | pending |
| iPhone disconnected, then resumed | pending | pending | pending |

For traffic stress run `node tests/load.mjs` on a laptop joined to the AP while recording a set. Record its request counts and timing logs. Leave the laptop joined for snapshots during the phone disconnect trial. GET /cpu once after each timed run and save its text. This calls vTaskGetRunTimeStats() in HTTP context with trace, statistics formatting and runtime statistics enabled in sdkconfig.defaults. Record each task's cumulative runtime and reported percentage with both idle tasks and the observation duration. The stats snapshot perturbs scheduling, so take it after the timing window. Record live heap and stack headroom separately if measured. CPU per task: pending hardware.

## Compiled resource summary

ESP-IDF 5.5.6 built the ESP32 application and bootloader. The linker size report gave 849,317 bytes total image size, including 605,230 bytes of flash code and 124,976 bytes of flash data. The padded application binary occupies 849,440 bytes of the 1,048,576-byte app partition. Static DRAM is 52,056 bytes (34,752 B BSS and 17,304 B initialized data), IRAM is 101,775 bytes and RTC slow memory is 56 bytes. Runtime stacks, queues and Wi-Fi heap allocations require separate live measurement.

## Pole demonstration

1. Place a fixed camera facing the bar ends at bar height. Put visible marks near each end, record frame rate, keep both marks and LED in frame, and film a level baseline. Keep perspective and camera roll fixed.
2. On USB, calibrate level, unrack and start a reference set. Perform three full strokes with a short still top. Stop, rack and save. Refresh Safari and select the saved set.
3. Start a second set at the same load and disconnect iPhone Wi-Fi. With the pole, lower the left end deliberately for at least 0.25 s during a longer rep. Film the sustained LED and rep pulse. Rejoin RepSense, select the recovered rep, stop before racking and compare against a level reference. For a history-gap trial miss more than 16 reps.
4. Calculate video duration from first descent through settled return using frame difference / fps. Calculate signed angle from atan2 of the two marks' vertical and horizontal separation after correcting baseline roll and image Y direction. Compare peak and sign with the app and note frame uncertainty. Repeat with a pause, partial press, unrack and rack. Record false counts and missed reps, mount orientation, firmware revision and actual camera discrepancies. Results: pending.

## Repeatable desktop checks

From the repository root, with GCC and Node available:

```sh
gcc -std=c99 -Wall -Wextra -Werror -Ifirmware/main tests/motion_test.c firmware/main/motion.c -o tests/motion_test.exe
node tests/replay.test.mjs ./tests/motion_test.exe
```

Synthetic input only. GCC exercised the production detector at 100 Hz. A clean stroke yielded 1400 ms and 0.00° peak. Adding a 3 s pause and an 8° excursion yielded 4400 ms and 8.00°. The synthetic feedback assertions exercised the 150 ms completion pulse and sustained tilt output. Partial motion, overlong pause and out-of-set rack motion produced no extra rep. The Node test consumed those C traces and exercised the shipped page script with simulated HTTP, DOM and storage. It checked save/refresh, disconnect/recovery, a 3.00 s and 8.0° comparison, 100 repeated polls without duplicates and a missing-sequence warning. Physical sensor noise, radio contention, Safari rendering and LED timing require the board trial above.

## Rubric and 15-minute interview outline

| Slide | Rubric weight | Evidence to show |
|---|---:|---|
| 1 · Design and scope | Planning 10% | Rigid mount, marked axes, camera checks, targets and repository link |
| 2 · Two sets on the pole | Demonstration 15% | Calibrate, go offline, observe LED and recover rep |
| 3 · Deadline path | Real-time 20% | ISR notification, task/resource table in README, timing lines for all three conditions |
| 4 · Device/phone contract | Communication 15% | Sample queue, command/reply tickets, eviction and reconnect cursor |
| 5 · Replay | Innovation 25% | Overlay actual durations, direction check and signed excursion comparison |
| 6 · Implementation and resources | Structure/quality 15% | Portable C tests, priorities/triggers/stacks, idf.py size totals and /cpu output |

Each team member should be able to trace one sample from INT through the LED and replay. Add the hardware measurements to slides 3 and 6 before the interview.
