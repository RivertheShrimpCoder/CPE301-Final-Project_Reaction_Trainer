#include "arduino_secrets.h"

// Miguel Rivera Hagler
// CPE 301 Final Project: Mobile FPS Reaction Time Trainer

#include <LiquidCrystal.h>
#include <Wire.h>
#include "RTClib.h"



const int RS = 41, EN = 39, D4 = 37, D5 = 35, D6 = 33, D7 = 31;
LiquidCrystal lcd(RS, EN, D4, D5, D6, D7);


RTC_DS3231 rtc;

#define RDA 0x80
#define TBE 0x20
volatile unsigned char *myUCSR0A = (unsigned char *)0x00C0;
volatile unsigned char *myUCSR0B = (unsigned char *)0x00C1;
volatile unsigned char *myUCSR0C = (unsigned char *)0x00C2;
volatile unsigned int  *myUBRR0  = (unsigned int *)0x00C4;
volatile unsigned char *myUDR0   = (unsigned char *)0x00C6;

// --- GPIO (LEDs, Buzzer, Buttons) Registers ---
volatile unsigned char *portB    = (unsigned char *)0x25;   // LEDs (52,50) & Buzzer (53)
volatile unsigned char *portDDRB = (unsigned char *)0x24;
volatile unsigned char *portL    = (unsigned char *)0x10B;  // LEDs (48,46)
volatile unsigned char *portDDRL = (unsigned char *)0x10A;

volatile unsigned char *portE    = (unsigned char *)0x2E;   // Buttons (2, 3, 5)
volatile unsigned char *portDDRE = (unsigned char *)0x2D;
volatile unsigned char *pinE     = (unsigned char *)0x2C;

volatile unsigned char *portG    = (unsigned char *)0x34;   // Button (4 - Reset)
volatile unsigned char *portDDRG = (unsigned char *)0x33;
volatile unsigned char *pinG     = (unsigned char *)0x32;

volatile unsigned char *portA    = (unsigned char *)0x22; // 4 Game LEDs (22, 23, 24, 25)
volatile unsigned char *portDDRA = (unsigned char *)0x21;

// --- Timer 1 Registers (Used for Buzzer Frequencies) ---
volatile unsigned char *myTCCR1A = (unsigned char *)0x80;
volatile unsigned char *myTCCR1B = (unsigned char *)0x81;
volatile unsigned char *myTCCR1C = (unsigned char *)0x82;
volatile unsigned char *myTIMSK1 = (unsigned char *)0x6F;
volatile unsigned char *myTIFR1  = (unsigned char *)0x36;
volatile unsigned int  *myTCNT1  = (unsigned int *)0x84;

// reload value for ISR
volatile unsigned int timer1Reload = 0;

//Analog
volatile unsigned char *my_ADMUX    = (unsigned char *)0x7C;
volatile unsigned char *my_ADCSRB   = (unsigned char *)0x7B;
volatile unsigned char *my_ADCSRA   = (unsigned char *)0x7A;
volatile unsigned int  *my_ADC_DATA = (unsigned int *)0x78;


// Global Variables and cool enums
enum SystemState {
  STATE_OFF,
  STATE_IDLE,
  STATE_ACTIVE,
  STATE_ERROR
};

enum LogEvent {
  LOG_POWER_OFF = 0,
  LOG_IDLE,
  LOG_ACTIVE,
  LOG_ERROR,
  LOG_CUSTOM
};

SystemState currentState = STATE_OFF;

// State Behavior Idle Flags

bool hasBooted = false;
bool idleFromTimeout = false;
unsigned int menuIndex = 0;

const char *menuModes[4] = {
  "Standard Mode*",
  "Distract Mode*",
  "Reflex Mode*",
  "Stats*"
};

// Interrupt Flag (changed inside ISR when ON/OFF button on Pin 2 is pressed)
volatile bool powerButtonFlag = false;

// millis() Stopwatches
unsigned long lastActivityTime = 0;
unsigned long lastSensorLogTime = 0;
const unsigned long IDLE_TIMEOUT_MS   = 60000UL;   // 1 minute of no input -> IDLE
const unsigned long OFF_TIMEOUT_MS    = 180000UL;  // 3 more minutes in IDLE -> OFF
const unsigned long SENSOR_LOG_MS     = 60000UL;   // 1 minute periodic log in ACTIVE
const unsigned long ROUND_DURATION_MS = 30000UL;
const int TRIALS_PER_ROUND = 5;

//Time management and Stat Arrays
const int MAX_TRIALS = 40;
unsigned int standardScore[TRIALS_PER_ROUND];
int standardCount = 0;

unsigned int distractScores[TRIALS_PER_ROUND];
int distractCount = 0;

unsigned int reflexScores[TRIALS_PER_ROUND];
int reflexCount = 0;

unsigned long roundStartTime = 0;
unsigned long cueStartTime = 0;
// Custom Down-Arrow
byte customArrow[8] = {
  0b00000,
  0b11111,
  0b11111,
  0b01110,
  0b01110,
  0b00100,
  0b00000,
  0b00000
};



void U0Init(int U0baud) {
  unsigned long FCPU = 16000000;
  unsigned int tbaud = (FCPU / 16 / U0baud - 1);
  *myUCSR0A = 0x20;
  *myUCSR0B = 0x18;
  *myUCSR0C = 0x06;
  *myUBRR0  = tbaud;
}

unsigned char kbhit() {
  return *myUCSR0A & RDA;
}

unsigned char getChar() {
  return *myUDR0;
}

void putChar(unsigned char U0pdata) {
  while ((*myUCSR0A & TBE) == 0);
  *myUDR0 = U0pdata;
}

void putStr(const char *str) {
  if (str == nullptr) return;
  while (*str != '\0') {
    putChar((unsigned char)*str);
    str++;
  }
}



unsigned int my_ticks(unsigned int freq) {
  if (freq == 0) return 0;
  double period      = 1.0 / (double)freq;
  double half_period = period / 2.0;
  double clk_period  = 0.0000000625; // 1 / 16MHz
  return (unsigned int)(half_period / clk_period + 0.5);
}

// Musical Note Frequencies (Hz)
unsigned int NOTE_A3  = 220;
unsigned int NOTE_C4  = 262;
unsigned int NOTE_E4  = 330;
unsigned int NOTE_F4  = 349;
unsigned int NOTE_G4  = 392;
unsigned int NOTE_A4  = 440;
unsigned int NOTE_B4  = 494;
unsigned int NOTE_C5  = 523;
unsigned int NOTE_D5  = 587;
unsigned int NOTE_Ef5 = 622; // E-flat 5
unsigned int NOTE_E5  = 659;
unsigned int NOTE_F5  = 698;
unsigned int NOTE_G5  = 784;
unsigned int NOTE_As5 = 932; // A-sharp 5
unsigned int NOTE_C6  = 1046;
unsigned int NOTE_Fs6 = 1479; // F-sharp 6

unsigned int allNotes[16] = {
  NOTE_A4, NOTE_B4, NOTE_C5, NOTE_D5, NOTE_E5, NOTE_F5, NOTE_G5, NOTE_C4,
  NOTE_E4, NOTE_G4, NOTE_Fs6, NOTE_Ef5, NOTE_As5, NOTE_F4, NOTE_C6, NOTE_A3
};

void setup_timer_regs() {
  *myTCCR1A = 0x00;
  *myTCCR1B = 0x00;
  *myTCCR1C = 0x00;
  *myTIMSK1 = 0x00;
  *myTIFR1 |= 0x01;
}

void myDelayShort(unsigned int ticks) {
  *myTCCR1B &= 0xF8;
  *myTCNT1   = (unsigned int)(65536 - ticks);
  *myTCCR1A  = 0x00;
  *myTCCR1B  = 0x01; 
  while ((*myTIFR1 & 0x01) == 0);
  *myTCCR1B &= 0xF8;
  *myTIFR1  |= 0x01;
}

void restMs(unsigned int duration_ms){
  *portB &= ~ 0x01;
  unsigned long start = millis();
  while (millis() - start < duration_ms);
}

void playTone(unsigned int freq, unsigned int duration_ms) {
  if (freq == 0 || duration_ms == 0) return;

  unsigned int half_ticks = my_ticks(freq);
  unsigned long total_toggles = ((unsigned long)duration_ms * 2UL * freq) / 1000UL;

  for (unsigned long i = 0; i < total_toggles; i++) {
    *portB ^= 0x01; // Toggle Pin 53 (PB0)
    myDelayShort(half_ticks);
  }
  *portB &= ~0x01; // Ensure buzzer rests LOW
}

void playJingle() {
  playTone(NOTE_C4, 250);
  restMs(25);
  playTone(NOTE_E4, 250);
  restMs(25);
  playTone(NOTE_G4, 350);
}

void playCountDown() {
  playTone(NOTE_C4, 400);
  restMs(500);
  playTone(NOTE_C4, 400);
  restMs(500);
  playTone(NOTE_C4, 400);
  restMs(500);
  playTone(NOTE_C5, 800);
}



void adc_init() {
  *my_ADCSRA |= 0x80; 
  *my_ADCSRA &= 0xDF; 
  *my_ADCSRA &= 0xF7; 
  *my_ADCSRA &= 0xF8; 
  *my_ADCSRA |= 0x07;

  *my_ADCSRB &= 0xF7; 
  *my_ADCSRB &= 0xF8; 

  *my_ADMUX  &= 0x7F; 
  *my_ADMUX  |= 0x40;
  *my_ADMUX  &= 0xDF; 
  *my_ADMUX  &= 0xE0; 
}

unsigned int adc_read(unsigned char adc_channel_num) {
  *my_ADMUX  &= 0xE0; 
  *my_ADCSRB &= 0xF7; 
  *my_ADMUX |= (adc_channel_num & 0x07);
  if (adc_channel_num & 0x08) {
    *my_ADCSRB |= 0x08;
  }

  *my_ADCSRA |= 0x40; 
  while ((*my_ADCSRA & 0x40) != 0); 
  return (*my_ADC_DATA & 0x03FF);
}



const char *eventToText(LogEvent ev, const char *customMsg) {
  if (ev == LOG_POWER_OFF) return "POWER OFF state";
  if (ev == LOG_IDLE)      return "IDLE state";
  if (ev == LOG_ACTIVE)    return "ACTIVE state";
  if (ev == LOG_ERROR)     return "ERROR state";
  if (ev == LOG_CUSTOM && customMsg != nullptr) return customMsg;
  return "UNKNOWN event";
}

void logSystemEvent(LogEvent ev, const char *customMsg = nullptr) {
  char timeBuf[12];
  DateTime now = rtc.now();

  snprintf(timeBuf, sizeof(timeBuf), "%02u:%02u:%02u", now.hour(), now.minute(), now.second());
  putStr(timeBuf);
  putStr(" - ");
  putStr(eventToText(ev, customMsg));
  putStr("\r\n");
}

// 1-minute logs

void checkActiveSensorLog(){
  if (currentState == STATE_ACTIVE && (millis() - lastSensorLogTime >= SENSOR_LOG_MS)){
    lastSensorLogTime = millis();
    char sensorMsg[48];
    unsigned int leftLight = adc_read(4);
    unsigned int rightLight = adc_read(5);
    snprintf(sensorMsg,sizeof(sensorMsg), "SensorData -> A4(L): %u | A5(R): %u", leftLight, rightLight);
    logSystemEvent(LOG_CUSTOM,sensorMsg);
  }
}


// ISR on start up

void isrPowerButton() {
  powerButtonFlag = true;
}

void handleResetHold(){

  stopBuzzerNote();
  *portA &= ~0x0F;

  *portB &= ~0x0A;
  *portL = (*portL & ~0x02) | 0x08;

  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("System Reset...");
  logSystemEvent (LOG_CUSTOM, "Reset Held -> ERROR");

  unsigned long db = millis();
  while (millis() - db < 50);
  while ((*pinG & 0x20) == 0);

  db = millis();
  while (millis() - db < 50);

  enterOffState();
}


 // state helpers 

void clearAllStateLEDs() {
  *portB &= ~0x02; 
  *portB &= ~0x08; 
  *portL &= ~0x02; 
  *portL &= ~0x08; 
}

void enterOffState() {
  clearAllStateLEDs();
  *portB |= 0x02; 
  *portB &= ~0x01; 
  stopBuzzerNote();
  *portA &= ~0x0F;
  lcd.clear();
  lcd.noDisplay();
  *portB &= ~0x10;
  currentState = STATE_OFF;
  hasBooted = false;
  logSystemEvent(LOG_POWER_OFF);
}

void enterIdleState(bool fromTimeout) {
  clearAllStateLEDs();
  *portA &= ~0x0F;
  *portB |= 0x08; 
  *portB |= 0x10;

  unsigned long lcdWait = millis();
  while (millis() - lcdWait < 50);

  lcd.begin(16,2);
  lcd.display();
  lcd.clear(); 

  idleFromTimeout = fromTimeout;
  menuIndex = 0;

  if (fromTimeout) {
   lcd.setCursor(0,0);
   lcd.print("IDLE - Press");
   lcd.setCursor(0,1);
   lcd.print("Right Button");
    
  }
  else{
    if(!hasBooted) {
      hasBooted = true;
      *portA |= 0x0F;
      lcd.setCursor(0,0);
      lcd.print("Hello, World!");
      playJingle();
      *portA &= ~0x0F;
      lcd.clear();
    }
    lcd.setCursor(0,0);
    lcd.print(menuModes[menuIndex]);
    printArrows();
  }
  lastActivityTime = millis();
  currentState = STATE_IDLE;
  logSystemEvent(LOG_IDLE);
}

void enterActiveState() {
  clearAllStateLEDs();
  *portL |= 0x02; 
  *portB |= 0x10;
  lcd.display();
  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print(menuModes[menuIndex]);
  printArrows();

  lastActivityTime = millis();
  lastSensorLogTime = millis();
  currentState = STATE_ACTIVE;
  logSystemEvent(LOG_ACTIVE);
}

void enterErrorState(const char *reason) {
  clearAllStateLEDs();
  *portL |= 0x08; 
  *portB &= ~0x01; 
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("ERROR! Hit Reset");
  lcd.setCursor(0, 1);
  lcd.print(reason);
  currentState = STATE_ERROR;
  logSystemEvent(LOG_ERROR, reason);
}

// Audio helpers

void startBuzzerNote(unsigned int freq) {
  if (freq == 0) {
    stopBuzzerNote();
    return;
  }

  timer1Reload = (unsigned int)(65536UL - (8000000UL / (unsigned long)freq));

  *myTCCR1A = 0x00;
  *myTCCR1B = 0x00;
  *myTCNT1    = timer1Reload;
  *myTIMSK1 |= 0x01;
  *myTCCR1B  = 0x01;
}

void stopBuzzerNote(){
  *myTCCR1B &= ~0x07;
  *myTIMSK1 &= ~0x01;
  *portB    &= ~0x01;
}


// menu helpers

void printArrows() {
  byte positions[5] = {0, 3, 7, 11, 15};
  for (int i = 0; i < 5; i++) {
    lcd.setCursor(positions[i], 1);
    lcd.write((byte)0);
  }
}


int runMenuSelection() {
  bool needRedraw = true;

  
  while (currentState == STATE_ACTIVE) {
    checkActiveSensorLog();
    
    if (powerButtonFlag) return -1;


    if (millis() - lastActivityTime >= IDLE_TIMEOUT_MS) {
      enterIdleState(true);
      return -1;
    }

    if ((*pinG & 0x20) == 0) {
      unsigned long debounceStart = millis();
      while (millis() - debounceStart < 200);
      while ((*pinG & 0x20) == 0);
      enterIdleState(false);
      return -1;
    }


    if (needRedraw) {
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print(menuModes[menuIndex]);
      printArrows();
      needRedraw = false;
    }


    if ((*pinE & 0x08) == 0) {
      lastActivityTime = millis();
      menuIndex = (menuIndex + 1) & 0x03;
      needRedraw = true;
      unsigned long debounceStart = millis();
      while (millis() - debounceStart < 200); 
      while ((*pinE & 0x08) == 0);           
    }

    if ((*pinE & 0x20) == 0) {
      lastActivityTime = millis();
      unsigned long debounceStart = millis();
      while (millis() - debounceStart < 200);
      while ((*pinE & 0x20) == 0);
      return (int)menuIndex;
    }
  }
  return -1;
}

const char* getRankTitle(unsigned int avgMs){
  if (avgMs < 205 ){
    return "Pro";
  }
  else if (avgMs < 240){
    return "Immortal";
  }
  else if (avgMs < 280){
    return "Diamond";
  }
  else if (avgMs < 330){
    return "Gold";
  }
  else if (avgMs < 390){
    return "Silver";
  }
  else{
    return "Bronze";
  }
}

const char* getReflexRankTitle(unsigned int avgMs) {
  if (avgMs < 300) {
    return "Pro";
  }
  else if (avgMs < 450) {
    return "Immortal";
  }
  else if (avgMs < 600) {
    return "Diamond";
  }
  else if (avgMs < 750) {
    return "Gold";
  }
  else if (avgMs < 900) {
    return "Silver";
  }
  else {
    return "Bronze";
  }
}


// Modes!!

void playStandardMode() {
  standardCount = 0;
  unsigned long totalMs = 0;
  *portA &= ~0x0F;

  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("Standard Ready");
  lcd.setCursor(0,1);
  lcd.print("5 Tries in 30s!");
  playCountDown();

  logSystemEvent(LOG_CUSTOM, "Standard Mode Started");
  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("Time Remaining");
  roundStartTime = millis();
  int lastShownSec = -1;

  while ((millis() - roundStartTime < ROUND_DURATION_MS) && (standardCount < TRIALS_PER_ROUND)) {
    if (powerButtonFlag) {
      *portA &= ~0x0F;
      return;
    }
    if((*pinG & 0x20) == 0) {
      handleResetHold();
      return;
    }

    while ((*pinE & 0x08) == 0) {
      if (powerButtonFlag || (millis() - roundStartTime >= ROUND_DURATION_MS)){
        break;
      }
    }

    unsigned long waitDuration = (unsigned long)random(2800, 5900);
    unsigned long waitStart = millis();


    while (millis() - waitStart < waitDuration) {
      if (powerButtonFlag){
        *portA &= ~0x0F;
        return;
      }
      if((*pinG & 0x20) == 0) {
        handleResetHold();
        return;
      }
      if (millis() - roundStartTime >= ROUND_DURATION_MS){
        break;
      }

      int secLeft = (int)((ROUND_DURATION_MS - (millis() - roundStartTime) + 999UL) / 1000UL);
      if (secLeft != lastShownSec) {
        lastShownSec = secLeft;
        lcd.setCursor(7,1);
        if (secLeft < 10) {
          lcd.print("0");
        }
        lcd.print(secLeft);
        
      }

      //Anti spam
      if ((*pinE & 0x08) == 0){
        while ((*pinE & 0x08) == 0 && (millis() - roundStartTime < ROUND_DURATION_MS ));
        waitStart = millis();
        waitDuration = (unsigned long)random(1500, 3000);
        
      }
    }

    if(millis() - roundStartTime >= ROUND_DURATION_MS){
      break;
    }

    *portA |= 0x0F;
    cueStartTime = millis();

    while(millis() - roundStartTime < ROUND_DURATION_MS){
      if(powerButtonFlag) {
        *portA & ~0x0F;
        return;
      }
    

      if((*pinG & 0x20) == 0){
        handleResetHold();
        return;
      }
       
      if ((*pinE & 0x08) == 0) {
        unsigned long reactionMs = millis() - cueStartTime;
        *portA &= ~0x0F;

        standardScore[standardCount] = (unsigned int)reactionMs;
        standardCount++;
        totalMs += reactionMs;


        unsigned long showStart = millis();
        while (millis() - showStart < 400 && (millis() - roundStartTime < ROUND_DURATION_MS));
          break;
      }

      if (millis() - cueStartTime >= 1500UL) {
        *portA &= ~0x0F;
        standardScore[standardCount] = 1500;
        standardCount++;
        totalMs += 1500UL;

        unsigned long showStart = millis();
        while (millis() - showStart < 250 && (millis() - roundStartTime < ROUND_DURATION_MS));
        break;
      }
    }
  }

  *portA &= ~0x0F;
  logSystemEvent(LOG_CUSTOM, "Standard Mode Complete");

  unsigned int avgMs = (standardCount > 0) ? (unsigned int)(totalMs / (unsigned long)standardCount) : 999;

  lcd.clear();
  lcd.setCursor(0,0);
  if (standardCount > 0) {
    lcd.print("Avg: ");
    lcd.print(avgMs);
    lcd.print(" ms");
  }
  else {
    lcd.print("No Hits Recorded");
  }

  lcd.setCursor(0, 1);
  lcd.print("Rank: ");
  lcd.print(getRankTitle(avgMs));

  unsigned long endDisplayStart = millis();
  while (millis() - endDisplayStart < 4000UL){
    if (powerButtonFlag) {
      return;
    }
    if ((*pinG & 0x20) == 0) {
      handleResetHold();
      return;
    }
  }
  
  lastActivityTime = millis();
}

void playDistractMode() {
  distractCount = 0;
  unsigned long totalMs = 0;
  *portA &= ~0x0F;

  int numNotes = sizeof(allNotes) / sizeof(allNotes[0]);
  bool buzzerOn = false;
  unsigned long nextAudioToggle = 0;

  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("Distract Ready");
  playCountDown();

  logSystemEvent(LOG_CUSTOM, "Distract Mode Started");
  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("Time Remianing");

  roundStartTime = millis();
  nextAudioToggle = roundStartTime + (unsigned long)random(100,400);
  int lastShownSec = -1;

  while ((millis() - roundStartTime < ROUND_DURATION_MS) && (distractCount < TRIALS_PER_ROUND)) {
    if (powerButtonFlag) {
      *portA &= ~0x0F;
      stopBuzzerNote();
      return;
    }
    if((*pinG & 0x20) == 0) {
      handleResetHold();
      return;
    }

    while ((*pinE & 0x08) == 0) {
      if (powerButtonFlag || (millis() - roundStartTime >= ROUND_DURATION_MS)){
        break;
      }
    }

    unsigned long waitDuration = (unsigned long)random(2800, 5900);
    unsigned long waitStart = millis();



    while (millis() - waitStart < waitDuration) {
      if (powerButtonFlag){
        *portA &= ~0x0F;
        stopBuzzerNote();
        return;
      }
      if((*pinG & 0x20) == 0) {
        handleResetHold();
        return;
      }
      if (millis() - roundStartTime >= ROUND_DURATION_MS){
        break;
      }

      if (millis() >= nextAudioToggle) {
        if (!buzzerOn) {
          int noteIdx = random(0, numNotes);
          startBuzzerNote(allNotes[noteIdx]);
          buzzerOn = true;
          if (random(0,100) < 25) {
            nextAudioToggle = millis() + (unsigned long)random(1500,3500);
          }
          else{
            nextAudioToggle = millis() + (unsigned long)random(120, 450);
          }
        }
        else{
          stopBuzzerNote();
          buzzerOn = false;
          nextAudioToggle = millis() + (unsigned long)random(150, 700);
        }
      }

      int secLeft = (int)((ROUND_DURATION_MS - (millis() - roundStartTime) + 999UL) / 1000UL);
      if (secLeft != lastShownSec) {
        lastShownSec = secLeft;
        lcd.setCursor(7,1);
        if (secLeft < 10) {
          lcd.print("0");
        }
        lcd.print(secLeft);
      }
      //Anti spam
      if ((*pinE & 0x08) == 0){
        while ((*pinE & 0x08) == 0 && (millis() - roundStartTime < ROUND_DURATION_MS ));
        waitStart = millis();
        waitDuration = (unsigned long)random(1500, 3000);
        
      }
    }

    if(millis() - roundStartTime >= ROUND_DURATION_MS){
      break;
    }

    *portA |= 0x0F;
    cueStartTime = millis();

    while(millis() - roundStartTime < ROUND_DURATION_MS) {
      if (powerButtonFlag) {
        *portA &= ~0x0F;
        stopBuzzerNote();
        return;
      }
      if((*pinG & 0x20) == 0){
        handleResetHold();
        return;
      }

      if (millis() >= nextAudioToggle) {
        if (!buzzerOn) {
          int noteIdx = random(0, numNotes);
          startBuzzerNote(allNotes[noteIdx]);
          buzzerOn = true;
          if(random(0,100) < 25) {
            nextAudioToggle = millis() + (unsigned long)random(1500,3500);
          }
          else{
            nextAudioToggle = millis() + (unsigned long)random(120,450);
          }
        }
        else {
          stopBuzzerNote();
          buzzerOn = false;
          nextAudioToggle = millis() + (unsigned long)random(150,700);
        }
      }
       
      if ((*pinE & 0x08) == 0) {
        unsigned long reactionMs = millis() - cueStartTime;
        *portA &= ~0x0F;
        stopBuzzerNote();
        buzzerOn = false;

        distractScores[distractCount] = (unsigned int)reactionMs;
        distractCount++;
        totalMs += reactionMs;

        unsigned long showStart = millis();
        while (millis() - showStart < 350 && (millis() - roundStartTime < ROUND_DURATION_MS));
          nextAudioToggle = millis() + (unsigned long)random(100,300);
          break;
      }

      if (millis() - cueStartTime >= 1500UL) {
        *portA &= ~0x0F;
        stopBuzzerNote();
        buzzerOn = false;


        distractScores[distractCount] = 1500;
        distractCount++;
        totalMs += 1500UL;


        unsigned long showStart = millis();
        while (millis() - showStart < 250 && (millis() - roundStartTime < ROUND_DURATION_MS));
        nextAudioToggle = millis() + (unsigned long)random(100,300);
        break;
      }
    }
  }

  *portA &= ~0x0F;
  stopBuzzerNote();
  logSystemEvent(LOG_CUSTOM, "Distract Mode Complete");

  unsigned int avgMs = (distractCount > 0) ? (unsigned int)(totalMs / (unsigned long)distractCount) : 999;

  lcd.clear();
  lcd.setCursor(0,0);
  if (distractCount > 0) {
    lcd.print("Avg: ");
    lcd.print(avgMs);
    lcd.print(" ms");
  }
  else {
    lcd.print("No Hits Recorded");
  }

  lcd.setCursor(0, 1);
  lcd.print("Rank: ");
  lcd.print(getRankTitle(avgMs));

  unsigned long endDisplayStart = millis();
  while (millis() - endDisplayStart < 4000UL){
    if (powerButtonFlag) {
      return;
    }
    if ((*pinG & 0x20) == 0) {
      handleResetHold();
      return;
    }
  }
  
  lastActivityTime = millis();
}

void playReflexMode() {
  reflexCount = 0;
  unsigned long totalMs = 0;
  *portA &= ~0x0F;

  const int LIGHT_DELTA = 75; 

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Reflex Ready");
  lcd.setCursor(0, 1);
  lcd.print("5 Swipes: L -> R");
  playCountDown();


  unsigned long leftSum = 0;
  unsigned long rightSum = 0;
  for (int i = 0; i < 8; i++) {
    leftSum  += adc_read(4);
    rightSum += adc_read(5);
  }
  int leftAmbient  = (int)(leftSum / 8UL);
  int rightAmbient = (int)(rightSum / 8UL);

  logSystemEvent(LOG_CUSTOM, "Reflex Mode Started");

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Reflex Try 1/");
  lcd.print(TRIALS_PER_ROUND);
  lcd.setCursor(0, 1);
  lcd.print("Place Hand Left ");

  while (reflexCount < TRIALS_PER_ROUND) {
    checkActiveSensorLog();
    if (powerButtonFlag) {
      *portA &= ~0x0F;
      return;
    }
    if ((*pinG & 0x20) == 0) {
      handleResetHold();
      return;
    }

    while (true) {
      if (powerButtonFlag) {
        *portA &= ~0x0F;
        return;
      }
      if ((*pinG & 0x20) == 0) {
        handleResetHold();
        return;
      }

      if ((leftAmbient - (int)adc_read(4)) < (LIGHT_DELTA / 3)) {
        break;
      }
    }

    while (true) {
      if (powerButtonFlag) {
        *portA &= ~0x0F;
        return;
      }
      if ((*pinG & 0x20) == 0) {
        handleResetHold();
        return;
      }

      int leftDrop = leftAmbient - (int)adc_read(4);
      if (leftDrop > LIGHT_DELTA) {
        unsigned long settleStart = millis();
        while (millis() - settleStart < 150);

        if ((leftAmbient - (int)adc_read(4)) > LIGHT_DELTA) {
          break;
        }
      }
    }


    unsigned long waitDuration = (unsigned long)random(2000, 4800);
    unsigned long waitStart = millis();
    bool liftedEarly = false;

    lcd.setCursor(0, 1);
    lcd.print("Hold! Wait LEDs.");

    while (millis() - waitStart < waitDuration) {
      if (powerButtonFlag) {
        *portA &= ~0x0F;
        return;
      }
      if ((*pinG & 0x20) == 0) {
        handleResetHold();
        return;
      }

      int leftDrop = leftAmbient - (int)adc_read(4);
      if (leftDrop < (LIGHT_DELTA / 3)) {
        lcd.setCursor(0, 1);
        lcd.print("Too Early! Hold ");
        unsigned long warnStart = millis();
        while (millis() - warnStart < 500);

        lcd.setCursor(0, 0);
        lcd.print("Reflex Try ");
        lcd.print(reflexCount + 1);
        lcd.print("/");
        lcd.print(TRIALS_PER_ROUND);
        lcd.setCursor(0, 1);
        lcd.print("Place Hand Left ");

        liftedEarly = true;
        break;
      }
    }

    if (liftedEarly) {
      continue;
    }

    lcd.setCursor(0, 1);
    lcd.print("MOVE TO RIGHT!  ");
    *portA |= 0x0F;
    cueStartTime = millis();

    while (true) {
      if (powerButtonFlag) {
        *portA &= ~0x0F;
        return;
      }
      if ((*pinG & 0x20) == 0) {
        *portA &= ~0x0F;
        handleResetHold();
        return;
      }

   
      int rightDrop = rightAmbient - (int)adc_read(5);
      if (rightDrop > LIGHT_DELTA) {
        unsigned long reactionMs = millis() - cueStartTime;
        *portA &= ~0x0F; 

        reflexScores[reflexCount] = (unsigned int)reactionMs;
        reflexCount++;
        totalMs += reactionMs;

        if (reflexCount < TRIALS_PER_ROUND) {
          lcd.setCursor(0, 0);
          lcd.print("Reflex Try ");
          lcd.print(reflexCount + 1);
          lcd.print("/");
          lcd.print(TRIALS_PER_ROUND);
          lcd.setCursor(0, 1);
          lcd.print("Place Hand Left ");
        }

        unsigned long pauseStart = millis();
        while (millis() - pauseStart < 250);
        break;
      }

      if (millis() - cueStartTime >= 3000UL) {
        *portA &= ~0x0F;
        reflexScores[reflexCount] = 3000;
        reflexCount++;
        totalMs += 3000UL;

        if (reflexCount < TRIALS_PER_ROUND) {
          lcd.setCursor(0, 0);
          lcd.print("Reflex Try ");
          lcd.print(reflexCount + 1);
          lcd.print("/");
          lcd.print(TRIALS_PER_ROUND);
          lcd.setCursor(0, 1);
          lcd.print("Place Hand Left ");
        }

        unsigned long pauseStart = millis();
        while (millis() - pauseStart < 250);
        break;
      }
    }
  }


  *portA &= ~0x0F;
  logSystemEvent(LOG_CUSTOM, "Reflex Mode Complete");

  unsigned int avgMs = (reflexCount > 0) ? (unsigned int)(totalMs / (unsigned long)reflexCount) : 999;

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Avg: ");
  lcd.print(avgMs);
  lcd.print(" ms");

  lcd.setCursor(0, 1);
  lcd.print("Rank: ");
  lcd.print(getReflexRankTitle(avgMs));

  unsigned long endDisplayStart = millis();
  while (millis() - endDisplayStart < 4000UL) {
    if (powerButtonFlag) {
      return;
    }
    if ((*pinG & 0x20) == 0) {
      handleResetHold();
      return;
    }
  }

  lastActivityTime = millis();
}

void printModeStatsSerial(const char *label, const unsigned int scores[], int count, bool isReflex) {
  checkActiveSensorLog();
  char lineBuf[72];

  putStr("--- ");
  putStr(label);
  putStr(" ---\r\n");

  if (count <= 0) {
    putStr("  No trials recorded yet.\r\n");
    return;
  }

  unsigned int fastest = scores[0];
  unsigned long sum = 0;

  putStr("  Trials (ms): ");
  for (int i = 0; i < count; i++) {
    sum += scores[i];
    if (scores[i] < fastest) {
      fastest = scores[i];
    }
    snprintf(lineBuf, sizeof(lineBuf), "%u%s", scores[i], (i < count - 1) ? ", " : "\r\n");
    putStr(lineBuf);
  }

  unsigned int avgMs = (unsigned int)(sum / (unsigned long)count);
  double mean = (double)sum / (double)count;
  double sqDiffSum = 0.0;

  for (int i = 0; i < count; i++) {
    double diff = (double)scores[i] - mean;
    sqDiffSum += diff * diff;
  }

  unsigned int stdDev = (unsigned int)(sqrt(sqDiffSum / (double)count) + 0.5);
  const char *rank = isReflex ? getReflexRankTitle(avgMs) : getRankTitle(avgMs);

  snprintf(lineBuf, sizeof(lineBuf),
           "  Fastest: %u ms | Avg: %u ms | StdDev: %u ms | Rank: %s\r\n",
           fastest, avgMs, stdDev, rank);
  putStr(lineBuf);
}

void showStatsScreen() {
  logSystemEvent(LOG_CUSTOM, "Viewed Stats Screen");

  putStr("\r\n================ SESSION STATS ================\r\n");
  printModeStatsSerial("Standard Mode", standardScore, standardCount, false);
  printModeStatsSerial("Distract Mode", distractScores, distractCount, false);
  printModeStatsSerial("Reflex Mode",   reflexScores,   reflexCount,   true);
  putStr("===============================================\r\n\r\n");

  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("Connect");
  lcd.setCursor(0,1);
  lcd.print("Computer");

  unsigned long waitStart = millis();
  while (millis() - waitStart < 3000UL) {
    if (powerButtonFlag) {
      return;
    }
    if((*pinG & 0x20) == 0) {
      handleResetHold();
      return;
    }
  }
  lastActivityTime = millis();
}


// setup and loop

void setup() {

  *portDDRB |= 0x02; 
  *portDDRB |= 0x08; 
  *portDDRL |= 0x02; 
  *portDDRL |= 0x08; 
  *portDDRB |= 0x01; 
  *portDDRB |= 0x10; 
  *portDDRA |= 0x0F; 

 
  *portDDRE &= ~0x10; 
  *portE    &= ~0x10;
  *portDDRE &= ~0x20;
  *portE    &= ~0x20;
  *portDDRG &= ~0x20;
  *portG    &= ~0x20;
  *portG    |= 0x20;
  *portDDRE &= ~0x08; 
  *portE    &= ~0x08;
  *portA    &= ~0x0F;



  U0Init(9600);
  setup_timer_regs();
  adc_init();

  lcd.begin(16, 2);
  lcd.createChar(0, customArrow);

  Wire.begin();
  rtc.begin();
  if (rtc.lostPower()) {
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }


  attachInterrupt(digitalPinToInterrupt(2), isrPowerButton, FALLING);

  randomSeed(adc_read(0));

  
  enterOffState();
}

void loop() {
  if (powerButtonFlag) {

    static unsigned long lastInterruptTime = 0;
    if (millis() - lastInterruptTime > 250) {
      lastInterruptTime = millis();
      if (currentState == STATE_OFF) {
        enterIdleState(false); 
      }
      else {
        enterOffState();
      }
    }
    powerButtonFlag = false;
  }


  if (currentState == STATE_OFF) {

  }
  else if (currentState == STATE_IDLE) {
    if ((*pinE & 0x28) != 0x28) {
      bool pressedScroll = ((*pinE & 0x08) == 0);
      bool pressedSelect = ((*pinE & 0x20) == 0);

      unsigned long debounceStart = millis();
      while (millis() - debounceStart < 200);
      while ((*pinE & 0x28) != 0x28);
    

      if(!idleFromTimeout && pressedScroll) {
        menuIndex = (menuIndex + 1) & 0x03;
        hasBooted = true;
        enterActiveState();
      }
      else if(!idleFromTimeout && pressedSelect) {
        enterActiveState();
        playStandardMode();
      }
      else {
        menuIndex = 0;
        enterActiveState();
      }
    }
    else if (millis() - lastActivityTime >= OFF_TIMEOUT_MS) {
      enterOffState();
    }
  }
  else if (currentState == STATE_ACTIVE) {

  
    checkActiveSensorLog();
    

    int chosenMode = runMenuSelection();
    if (chosenMode == 0)      playStandardMode();
    else if (chosenMode == 1) playDistractMode();
    else if (chosenMode == 2) playReflexMode();
    else if (chosenMode == 3) showStatsScreen();
  }
  else if (currentState == STATE_ERROR) {
    if ((*pinG & 0x20) == 0) {
      unsigned long debounceStart = millis();
      while (millis() - debounceStart < 200);
      while ((*pinG & 0x20) == 0);
      enterIdleState(false);
    }
  }

  
}

// ISR 
  ISR(TIMER1_OVF_vect) {
    *myTCNT1 = timer1Reload;
    *portB ^= 0x01;
  }

