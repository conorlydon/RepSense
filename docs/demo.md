# RepSense interview rehearsal

Aim for seven minutes and keep 30 seconds spare. One person handles the pole while a second operates the dashboard. Keep a short locally stored video of a successful run. Record the physical LED and dashboard together before the interview.

| Time | Show | Explain |
|---|---|---|
| 0:00–0:30 | Hold the mounted pole level | “RepSense helps a lifter compare the tempo and left-to-right tilt of their own repetitions. The bar gives immediate LED feedback, even if the phone leaves the network.” |
| 0:30–1:15 | Show the live axes, calibrate, then raise the right end slightly | The sensor reads acceleration and angular velocity. Confirm positive tilt to establish direction. |
| 1:15–2:15 | Select bench, hold still for 0.4 s after starting, do two complete strokes, stop and save | The detector looks for a descent, enough travel, reversal and return. A counted rep lights the LED for 150 ms. |
| 2:15–3:30 | Start a second set, do one rep, switch phone Wi-Fi off, do two more, then reconnect | Keep the same tab open. Hold a tilt beyond 5° for more than 250 ms, then level out so the rep pulse is visible. The device retains 16 traces. Rejoin RepSense manually if needed. Show the recovered traces and count before stopping. |
| 3:30–4:30 | Compare the longer tilted rep with a saved rep | Both series use elapsed time and the same angle scale. Only describe left/right after checking orientation. |
| 4:30–5:30 | Trace a sample through the three tasks | Priorities 12, 8 and 3. Core 1 handles sampling and feedback. Core 0 handles networking. The queues transfer data and commands without requiring the detector to wait for the phone. |
| 5:30–6:15 | Show edge() and acquire() in firmware/main/main.c | The interrupt posts its timestamp and yields. A late reader takes the newest edge because the sensor exposes only the latest data. We count estimated missing periods separately. |
| 6:15–7:00 | Show the timing table and CPU snapshot | Explain worst-case completion time, faults and which conditions were measured. Leave the remaining 30 seconds for delays. |

## Alternative demonstrations

- **Sensor.** Stop and save first. Open Sensor recovery test and press Pause sensor interrupts. The board turns off the MPU data-ready signal. The normal timeout path recovers the sensor. Show the recovery message, confirm fresh acceleration and recalibrate. This exercises an interrupt failure without moving a live wire. A disconnected I²C device is a separate fault.
- **Network load.** Join the laptop to RepSense. Run `node tests/load.mjs 20` beside normal phone polling. Do a rep while it runs. Show successful requests, rate, worst completion delay and fault counts. Use the default 60 seconds for formal measurements.
- **Serial link.** Close the monitor while continuing a set. Read /timing in the browser. Serial is a logging output. Closing the monitor has no protocol state to restore. Physically removing USB power can reboot the board and erase volatile history. Reopening a serial port can also toggle reset lines.

## Questions everyone should be able to answer

- Why a queue of 24? It stores roughly 240 ms of samples. Any backlog above a single period already threatens the deadline. The reader counts and drops excess samples instead of blocking.
- Why a single reply? One HTTP task serialises requests. Each internal ticket distinguishes the expected reply from a late one.
- What if a request times out? Poll state before retrying. The command could already have executed.
- Why is 250 ms different from 10 ms? One qualifies sustained tilt. The other limits response time after the deciding sample.
- What can fool the detector? Loose mounting, double integration drift, horizontal motion and rotating the bar in place in curl mode. The device measures the bar, not full-body technique.
- With another week? Compare several users and speeds against frame-counted video, measure the physical interrupt and LED edges with a logic analyser, and tune thresholds on those labelled trials.
