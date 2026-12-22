#include <Arduino.h>
#include <IRremote.hpp>
#include <soc/usb_serial_jtag_reg.h>
#include "config.h"

// roads, light colors and controller states
enum Road { ROAD_A, ROAD_B };
enum Color { RED, ORANGE, GREEN };
enum State { NORMAL_GREEN, NORMAL_ORANGE, EMERGENCY_CLEAR, EMERGENCY_GREEN_STATE, EMERGENCY_ORANGE };

// ---------- shared data (protected by stateMutex) ----------
State state = NORMAL_GREEN;
Road activeRoad = ROAD_A;      // road that is green or orange, the other one is red
Road emergencyRoad = ROAD_A;   // road of the emergency vehicle
int greenTimeA = 15;
int greenTimeB = 15;
TickType_t phaseEnd = 0;       // time when the current phase ends

// mutex for the shared data, semaphore to signal an emergency
SemaphoreHandle_t stateMutex;
SemaphoreHandle_t emergencySemaphore;

// PWM channels for the RGB LED and the buzzer
#define CH_RED     0
#define CH_GREEN   1
#define CH_BLUE    2
#define CH_BUZZER  6   // own timer, channel 3 shares a timer with blue

// ---------- helper functions ----------

// returns the other road
Road otherRoad(Road road) {
  return (road == ROAD_A) ? ROAD_B : ROAD_A;
}

// color of one road: only the active road can be green or orange
Color colorOf(Road road, State s, Road active) {
  if (road != active) return RED;
  if (s == NORMAL_GREEN || s == EMERGENCY_GREEN_STATE) return GREEN;
  return ORANGE;
}

// color name for the serial monitor
const char *colorName(Color c) {
  if (c == GREEN) return "GREEN ";
  if (c == ORANGE) return "ORANGE";
  return "RED   ";
}

// reads the green time of a road set by the potentiometer
int greenTimeOf(Road road) {
  xSemaphoreTake(stateMutex, portMAX_DELAY);
  int t = (road == ROAD_A) ? greenTimeA : greenTimeB;
  xSemaphoreGive(stateMutex);
  return t;
}

// moves to a new state and sets how long it lasts
void setState(State newState, Road road, int seconds) {
  xSemaphoreTake(stateMutex, portMAX_DELAY);
  state = newState;
  activeRoad = road;
  phaseEnd = xTaskGetTickCount() + pdMS_TO_TICKS(seconds * 1000);
  xSemaphoreGive(stateMutex);
}

// light A: RGB LED is common anode, so 255 = off
void showLightA(Color c) {
  int red = 0, green = 0;
  if (c == RED) red = 255;
  if (c == GREEN) green = 255;
  if (c == ORANGE) { red = 255; green = 60; }
  ledcWrite(CH_RED, 255 - red);
  ledcWrite(CH_GREEN, 255 - green);
  ledcWrite(CH_BLUE, 255);
}

// light B: separate red, green and yellow LEDs
void showLightB(Color c) {
  digitalWrite(PIN_B_RED, c == RED);
  digitalWrite(PIN_B_GREEN, c == GREEN);
  digitalWrite(PIN_B_YELLOW, c == ORANGE);
}

// ---------- task 1: traffic light controller ----------
void controllerTask(void *parameters) {
  // start with road A green
  setState(NORMAL_GREEN, ROAD_A, greenTimeOf(ROAD_A));

  while (1) {
    // wait until the phase ends or an emergency comes
    TickType_t now = xTaskGetTickCount();
    TickType_t waitTime = (phaseEnd > now) ? phaseEnd - now : 0;

    if (xSemaphoreTake(emergencySemaphore, waitTime) == pdTRUE) {
      // read the road of the emergency vehicle
      xSemaphoreTake(stateMutex, portMAX_DELAY);
      Road x = emergencyRoad;
      xSemaphoreGive(stateMutex);

      // X already green: give it 30 s, otherwise Y goes orange first
      if (activeRoad == x) {
        setState(EMERGENCY_GREEN_STATE, x, EMERGENCY_GREEN);
      } else {
        setState(EMERGENCY_CLEAR, activeRoad, ORANGE_TIME);
      }
      continue;
    }

    // phase finished, go to the next one
    Road next = otherRoad(activeRoad);
    switch (state) {
      case NORMAL_GREEN:
        setState(NORMAL_ORANGE, activeRoad, ORANGE_TIME);
        break;
      case NORMAL_ORANGE:
        setState(NORMAL_GREEN, next, greenTimeOf(next));
        break;
      case EMERGENCY_CLEAR:
        setState(EMERGENCY_GREEN_STATE, next, EMERGENCY_GREEN);
        break;
      case EMERGENCY_GREEN_STATE:
        setState(EMERGENCY_ORANGE, activeRoad, ORANGE_TIME);
        break;
      case EMERGENCY_ORANGE:
        setState(NORMAL_GREEN, next, greenTimeOf(next));      // Y starts a new cycle
        break;
    }
  }
}

// ---------- task 2: potentiometer ----------
void potTask(void *parameters) {
  while (1) {
    // map the pot to 10..20 s for road A
    int a = map(analogRead(PIN_POT), 0, 4095, MIN_GREEN, MAX_GREEN);

    // road B takes the rest of the 30 s
    xSemaphoreTake(stateMutex, portMAX_DELAY);
    greenTimeA = a;
    greenTimeB = TOTAL_GREEN - a;
    xSemaphoreGive(stateMutex);

    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

// ---------- task 3: IR receiver ----------
void irTask(void *parameters) {
  IrReceiver.begin(PIN_IR, DISABLE_LED_FEEDBACK);

  while (1) {
    if (IrReceiver.decode()) {
      // read the pressed key and get ready for the next one
      int key = IrReceiver.decodedIRData.command;
      bool repeat = IrReceiver.decodedIRData.flags & IRDATA_FLAGS_IS_REPEAT;
      IrReceiver.resume();

      if (!repeat && (key == IR_KEY_1 || key == IR_KEY_2)) {
        // accept the emergency only during the normal cycle
        xSemaphoreTake(stateMutex, portMAX_DELAY);
        bool normal = (state == NORMAL_GREEN || state == NORMAL_ORANGE);
        if (normal) emergencyRoad = (key == IR_KEY_1) ? ROAD_A : ROAD_B;
        xSemaphoreGive(stateMutex);

        // wake up the controller
        if (normal) xSemaphoreGive(emergencySemaphore);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

// ---------- task 4: traffic lights ----------
void lightsTask(void *parameters) {
  while (1) {
    // copy the current state
    xSemaphoreTake(stateMutex, portMAX_DELAY);
    State s = state;
    Road active = activeRoad;
    xSemaphoreGive(stateMutex);

    // update both lights
    showLightA(colorOf(ROAD_A, s, active));
    showLightB(colorOf(ROAD_B, s, active));
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

// ---------- task 5: siren ----------
void sirenTask(void *parameters) {
  bool highTone = false;

  while (1) {
    // siren is on until the emergency road turns orange
    xSemaphoreTake(stateMutex, portMAX_DELAY);
    bool sirenOn = (state == EMERGENCY_CLEAR || state == EMERGENCY_GREEN_STATE);
    xSemaphoreGive(stateMutex);

    // switch between two tones, or stay silent
    if (sirenOn) {
      highTone = !highTone;
      ledcWriteTone(CH_BUZZER, highTone ? 1100 : 650);
    } else {
      ledcWriteTone(CH_BUZZER, 0);
    }
    vTaskDelay(pdMS_TO_TICKS(300));
  }
}

// ---------- task 6: serial monitor ----------
void monitorTask(void *parameters) {
  const char *stateNames[] = {"NORMAL GREEN", "NORMAL ORANGE", "EMERGENCY CLEAR", "EMERGENCY GREEN", "EMERGENCY ORANGE"};

  while (1) {
    // copy the shared data
    xSemaphoreTake(stateMutex, portMAX_DELAY);
    State s = state;
    Road active = activeRoad;
    int a = greenTimeA, b = greenTimeB;
    int left = (int)(phaseEnd - xTaskGetTickCount()) * portTICK_PERIOD_MS / 1000;
    xSemaphoreGive(stateMutex);
    if (left < 0) left = 0;

    // print one status line every second
    Serial.printf("A: %s  B: %s  | %-16s | left: %2d s | green A: %d s  green B: %d s\n",
                  colorName(colorOf(ROAD_A, s, active)), colorName(colorOf(ROAD_B, s, active)),
                  stateNames[s], left, a, b);
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

void setup() {
  Serial.begin(115200);

  // free GPIO 19/20 from the USB peripheral (buzzer is on 20)
  CLEAR_PERI_REG_MASK(USB_SERIAL_JTAG_CONF0_REG, USB_SERIAL_JTAG_USB_PAD_ENABLE);

  // light A (PWM), light B and buzzer
  ledcSetup(CH_RED, 5000, 8);   ledcAttachPin(PIN_A_RED, CH_RED);
  ledcSetup(CH_GREEN, 5000, 8); ledcAttachPin(PIN_A_GREEN, CH_GREEN);
  ledcSetup(CH_BLUE, 5000, 8);  ledcAttachPin(PIN_A_BLUE, CH_BLUE);
  ledcSetup(CH_BUZZER, 1000, 8); ledcAttachPin(PIN_BUZZER, CH_BUZZER);
  pinMode(PIN_B_RED, OUTPUT);
  pinMode(PIN_B_GREEN, OUTPUT);
  pinMode(PIN_B_YELLOW, OUTPUT);

  // first reading of the potentiometer before the cycle starts
  greenTimeA = map(analogRead(PIN_POT), 0, 4095, MIN_GREEN, MAX_GREEN);
  greenTimeB = TOTAL_GREEN - greenTimeA;

  // create the mutex and the semaphore
  stateMutex = xSemaphoreCreateMutex();
  emergencySemaphore = xSemaphoreCreateBinary();

  // start the 6 tasks (higher number = higher priority)
  xTaskCreatePinnedToCore(controllerTask, "Controller", 4096, NULL, 3, NULL, 1);
  xTaskCreatePinnedToCore(irTask, "IR", 4096, NULL, 2, NULL, 1);
  xTaskCreatePinnedToCore(lightsTask, "Lights", 2048, NULL, 2, NULL, 1);
  xTaskCreatePinnedToCore(potTask, "Pot", 2048, NULL, 1, NULL, 1);
  xTaskCreatePinnedToCore(sirenTask, "Siren", 2048, NULL, 1, NULL, 1);
  xTaskCreatePinnedToCore(monitorTask, "Monitor", 4096, NULL, 1, NULL, 1);

  // setup task is not needed anymore
  vTaskDelete(NULL);
}

void loop() {
}
