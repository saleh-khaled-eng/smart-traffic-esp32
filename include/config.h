#pragma once

// Light A: RGB LED (common anode)
#define PIN_A_RED     42
#define PIN_A_GREEN   41
#define PIN_A_BLUE    40

// Light B: red, green and yellow LEDs
#define PIN_B_RED     39
#define PIN_B_GREEN   38
#define PIN_B_YELLOW  37

#define PIN_POT       1
#define PIN_IR        4    // moved from 19 (USB D- pin)
#define PIN_BUZZER    20

// Times in seconds
#define TOTAL_GREEN      30
#define MIN_GREEN        10
#define MAX_GREEN        20
#define ORANGE_TIME      3
#define EMERGENCY_GREEN  30

// Remote keys
#define IR_KEY_1  0x45   // emergency from road A
#define IR_KEY_2  0x46   // emergency from road B
