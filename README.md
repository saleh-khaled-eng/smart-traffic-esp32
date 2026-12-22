# Smart Traffic Intersection (ESP32-S3 + FreeRTOS)

A two-road traffic light controller that gives an emergency vehicle priority, built with six FreeRTOS tasks on an ESP32-S3.

![Circuit on the breadboard](docs/circuit.jpg)

## How it works

- **Normal cycle:** roads A and B take turns: green, 3 s of orange, then red. The two green times always add up to 30 s. A potentiometer splits them, so road A gets 10 to 20 s and road B gets the rest.
- **Emergency:** a key on an IR remote plays the emergency vehicle. The other road goes orange then red, the emergency road gets 30 s of green, and a buzzer plays a two-tone siren.

![State diagram](docs/state-diagram.jpg)

## FreeRTOS design

| Task | Priority | Job |
|---|---|---|
| `controllerTask` | 3 | State machine; waits for the end of a phase or an emergency |
| `irTask` | 2 | Decodes the remote and signals the controller |
| `lightsTask` | 2 | Drives both lights every 50 ms |
| `potTask` | 1 | Reads the potentiometer every 200 ms |
| `sirenTask` | 1 | Switches the buzzer between 650 Hz and 1100 Hz |
| `monitorTask` | 1 | Prints a status line every second |

The controller waits on a binary semaphore with a timeout equal to the time left in the phase. One call keeps the normal timing and also reacts at once to an emergency, without polling. A mutex protects the shared state.

## Hardware

ESP32-S3-DevKitC-1, common-anode RGB LED (road A), red/green/yellow LEDs (road B), potentiometer, IR receiver and remote, buzzer, 330 ohm resistors. Pins are in `include/config.h`.

A lesson from the build: the IR receiver did not work on GPIO 19, which is also the USB D- pin of the ESP32-S3. Moving it to GPIO 4 fixed it.

## Build

Open the folder in PlatformIO and run `pio run -t upload`, then `pio device monitor`. Remote codes can differ, so check `IR_KEY_1` and `IR_KEY_2` in `include/config.h`.

## Author

Saleh Khaled, individual coursework at KFUPM, 2026. Uses the [IRremote](https://github.com/Arduino-IRremote/Arduino-IRremote) library.
