
# CPE 301 Final Project: Mobile FPS Reaction Time Trainer

- **Group Name:** Individual Submission : Group 9
- **Team Members:** Miguel Rivera Hagler (5009101352)
- **Course:** CPE 301.1001 – Embedded Systems Design (Fall 2026)

## Overview
A reaction-time training system featuring four hardware-indicated states (`OFF`, `IDLE`, `ACTIVE`, `ERROR`), external interrupt startup/power control, DS3231 RTC serial event logging, a 16x2 LCD menu interface, Timer 1 piezo audio cues, and dual photoresistor light sensors.

## Game Modes
1. **Standard Mode:** 30-second reaction test with randomized visual LED cues and `ms` timing.
2. **Distract Mode:** 30-second reaction test with randomized Timer 1 buzzer tones as audio distractions.
3. **Reflex Mode:** 5-trial left-to-right hand-swipe test using photoresistors on `A4` and `A5`.
4. **Stats:** Outputs trial times, fastest time, average, standard deviation, and FPS rank to the Serial Monitor (9600 baud).
