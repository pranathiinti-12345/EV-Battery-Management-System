#define BLYNK_TEMPLATE_ID "TMPL3kv0kdWoE"
#define BLYNK_TEMPLATE_NAME "EV Battery Management System"
#define BLYNK_AUTH_TOKEN "leCPmMdARM2C9WYxidfXajVd1qyzVkel"

#define BLYNK_PRINT Serial

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>

char ssid[] = "Wokwi-GUEST";
char pass[] = ""; 
#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

LiquidCrystal_I2C lcd(0x27, 16, 2);

// CHANGE ONLY THIS VALUE TO TEST 4, 8 OR 16 CELLS
constexpr int CELL_COUNT = 16;

// Battery analysis data shared with other BMS modules
struct BatteryAnalysis {
  float cellVoltage[CELL_COUNT];

  int cellCount;
  int weakestCell;
  int strongestCell;

  float minimumVoltage;
  float maximumVoltage;
  float voltageImbalance;

  float stateOfCharge;
  float dischargeRate;
  float adaptiveLimit;

  bool imbalanceWarning;
  int trend;
};

// Trend values
enum TrendType {
  TREND_STARTING,
  TREND_INCREASING,
  TREND_DECREASING,
  TREND_STABLE
};

BatteryAnalysis batteryData;
// Task 2: Moving average noise filter
const int FILTER_WINDOW = 5;

float voltageSamples[CELL_COUNT][FILTER_WINDOW] = {0};
float filteredVoltage[CELL_COUNT] = {0};

int sampleIndex[CELL_COUNT] = {0};
int sampleCount[CELL_COUNT] = {0};

// ===== TASK 2: PROTECTION SYSTEM =====

enum ProtectionState {
  PROTECTION_NORMAL,
  PROTECTION_FAULT_PENDING,
  PROTECTION_FAULT,
  PROTECTION_RECOVERY
};

ProtectionState protectionState = PROTECTION_NORMAL;

bool relayCommand = true;

unsigned long stateStartTime = 0;
unsigned long lastProtectionCheck = 0;

const unsigned long PROTECTION_CHECK_INTERVAL = 100;
const unsigned long FAULT_DEBOUNCE_MS = 1000;
const unsigned long RECOVERY_WAIT_MS = 3000;

// Sensor monitoring
float previousSensorVoltage = 0.0;
unsigned long lastSensorChangeTime = 0;
bool sensorInitialized = false;
bool sensorFaultActive = false;
bool simulateFrozenSensor = false;
// Individual sensor tracking for each cell
float previousCellVoltage[CELL_COUNT] = {0};

unsigned long lastSensorUpdateTime[CELL_COUNT] = {0};


bool cellSensorInitialized[CELL_COUNT] = {false};

// Sensor fault flags
bool outOfRangeFault = false;
bool suddenJumpFault = false;
bool frozenSensorFault = false;

const float SENSOR_MIN_VOLTAGE = 2.5;
const float SENSOR_MAX_VOLTAGE = 4.3;
const float MAX_VOLTAGE_JUMP = 0.25;
const unsigned long SENSOR_FROZEN_MS = 5000;
float previousFilteredVoltage[CELL_COUNT] = {0};

bool loadTransientDetected = false;
bool isolatedNoiseDetected = false;

const float COMMON_CHANGE_THRESHOLD = 0.015;
const float ISOLATED_CHANGE_THRESHOLD = 0.025;

float previousImbalance = 0.0;
bool firstReading = true;

unsigned long previousUpdate = 0;
unsigned long lastBlynkUpdate = 0;
const unsigned long BLYNK_UPDATE_INTERVAL = 2000;
unsigned long sampleNumber = 0;
#define TELEMETRY_QUEUE_SIZE 20

struct TelemetryEvent {
  float voltage;
  int weakestCell;
  int strongestCell;
  int relayStatus;
  int faultState;
};

TelemetryEvent telemetryQueue[TELEMETRY_QUEUE_SIZE];

int queueHead = 0;
int queueTail = 0;
int queueCount = 0;
unsigned long lastWiFiRetry = 0;
unsigned long lastBlynkRetry = 0;

const unsigned long WIFI_RETRY_INTERVAL = 5000;
const unsigned long BLYNK_RETRY_INTERVAL = 5000;
float lastSentImbalance = -1.0;
int lastSentFaultState = -1;
int lastSentRelayStatus = -1;

const float VOLTAGE_CHANGE_THRESHOLD = 0.02;
// ===== TASK 6: ENTERPRISE ANALYTICS =====

unsigned long systemStartTime = 0;
int totalFaultCount = 0;
int lastOperatingState = -1;

float batteryRiskScore = 0;

unsigned long lastAnalyticsUpdate = 0;
const unsigned long ANALYTICS_INTERVAL = 5000;

bool analyticsInitialized = false;

// Simulated battery conditions
float simulatedSoC = 50.0;
float simulatedDischargeRate = 1.0;

// Initialize cell voltages automatically
void initializeBattery() {
  for (int i = 0; i < CELL_COUNT; i++) {
    batteryData.cellVoltage[i] = 3.70;
    lastSensorUpdateTime[i] = millis();
  }



  batteryData.cellCount = CELL_COUNT;
}

// Demonstration adaptive threshold model.
// These values are for simulation, NOT real battery protection.
float calculateAdaptiveLimit(float soc, float dischargeRate) {
  float limit = 0.025
              + ((100.0 - soc) * 0.0001)
              + (dischargeRate * 0.002);

  // Keep demonstration values within a defined range
  if (limit < 0.020) limit = 0.020;
  if (limit > 0.060) limit = 0.060;

  return limit;
}

// Main battery analysis engine
void analyseBattery() {
  batteryData.minimumVoltage = batteryData.cellVoltage[0];
  batteryData.maximumVoltage = batteryData.cellVoltage[0];

  batteryData.weakestCell = 1;
  batteryData.strongestCell = 1;

  for (int i = 1; i < CELL_COUNT; i++) {

    if (batteryData.cellVoltage[i] <
        batteryData.minimumVoltage) {

      batteryData.minimumVoltage =
        batteryData.cellVoltage[i];

      batteryData.weakestCell = i + 1;
    }

    if (batteryData.cellVoltage[i] >
        batteryData.maximumVoltage) {

      batteryData.maximumVoltage =
        batteryData.cellVoltage[i];

      batteryData.strongestCell = i + 1;
    }
  }

  batteryData.voltageImbalance =
    batteryData.maximumVoltage -
    batteryData.minimumVoltage;

  batteryData.stateOfCharge = simulatedSoC;
  batteryData.dischargeRate = simulatedDischargeRate;

  batteryData.adaptiveLimit =
    calculateAdaptiveLimit(
      simulatedSoC,
      simulatedDischargeRate
    );

  // Determine imbalance trend
  if (firstReading) {
    batteryData.trend = TREND_STARTING;
    firstReading = false;
  }
  else if (batteryData.voltageImbalance >
           previousImbalance + 0.001) {

    batteryData.trend = TREND_INCREASING;
  }
  else if (batteryData.voltageImbalance <
           previousImbalance - 0.001) {

    batteryData.trend = TREND_DECREASING;
  }
  else {
    batteryData.trend = TREND_STABLE;
  }

  batteryData.imbalanceWarning =
    batteryData.voltageImbalance >
    batteryData.adaptiveLimit;

  previousImbalance = batteryData.voltageImbalance;
}

// Reusable interface for other BMS modules
const BatteryAnalysis& getBatteryData() {
  return batteryData;
}

// Convert trend into readable text
const char* getTrendName(int trend) {
  switch (trend) {
    case TREND_STARTING: return "Starting";
    case TREND_INCREASING: return "Increasing";
    case TREND_DECREASING: return "Decreasing";
    default: return "Stable";
  }
}

// Display battery analysis
void printBatteryData() {
  const BatteryAnalysis& data = getBatteryData();

  Serial.println("\n========== BMS TASK 1 ==========");

  Serial.print("Number of cells: ");
  Serial.println(data.cellCount);

  for (int i = 0; i < CELL_COUNT; i++) {
    Serial.print("Cell ");
    Serial.print(i + 1);
    Serial.print(": ");
    Serial.print(data.cellVoltage[i], 3);
    Serial.println(" V");
  }

  Serial.print("Weakest cell: ");
  Serial.println(data.weakestCell);

  Serial.print("Strongest cell: ");
  Serial.println(data.strongestCell);

  Serial.print("Minimum voltage: ");
  Serial.println(data.minimumVoltage, 3);

  Serial.print("Maximum voltage: ");
  Serial.println(data.maximumVoltage, 3);

  Serial.print("Voltage imbalance: ");
  Serial.print(data.voltageImbalance, 3);
  Serial.println(" V");

  Serial.print("SoC: ");
  Serial.print(data.stateOfCharge, 1);
  Serial.println("%");

  Serial.print("Discharge rate: ");
  Serial.print(data.dischargeRate, 2);
  Serial.println(" C");

  Serial.print("Adaptive limit: ");
  Serial.print(data.adaptiveLimit, 3);
  Serial.println(" V");

  Serial.print("Trend: ");
  Serial.println(getTrendName(data.trend));

  Serial.print("Imbalance warning: ");
  Serial.println(data.imbalanceWarning ? "YES" : "NO");

  Serial.print("Analysis structure memory: ");
  Serial.print(sizeof(BatteryAnalysis));
  Serial.println(" bytes");

  Serial.print("Cell array memory: ");
  Serial.print(sizeof(batteryData.cellVoltage));
  Serial.println(" bytes");

  Serial.println("================================");
}

// Simulate small changes in cell readings
void updateSimulatedCells() {
  sampleNumber++;

  if (sampleNumber % 2 == 1) {
    batteryData.cellVoltage[1] -= 0.005;
  }
  else {
    batteryData.cellVoltage[1] += 0.003;
  }

  for (int i = 0; i < CELL_COUNT; i++) {
    if (!(simulateFrozenSensor && i == 0)) {
      lastSensorUpdateTime[i] = millis();
    }
  }
}
const char* getProtectionStateName(ProtectionState state) {
  switch (state) {
    case PROTECTION_NORMAL: return "NORMAL";
    case PROTECTION_FAULT_PENDING: return "FAULT_PENDING";
    case PROTECTION_FAULT: return "FAULT";
    case PROTECTION_RECOVERY: return "RECOVERY";
  }
  return "UNKNOWN";
}

void changeProtectionState(ProtectionState newState) {
  if (protectionState == newState) return;

  Serial.print("[");
  Serial.print(millis());
  Serial.print(" ms] ");

  Serial.print(getProtectionStateName(protectionState));
  Serial.print(" -> ");
  Serial.println(getProtectionStateName(newState));

  protectionState = newState;
  stateStartTime = millis();

  if (newState == PROTECTION_FAULT) {
    relayCommand = false;
    Serial.println("Relay command: OFF");
  }

  if (newState == PROTECTION_NORMAL) {
    relayCommand = true;
    Serial.println("Relay command: ON");
  }
}
void updateNoiseFilter() {
  for (int i = 0; i < CELL_COUNT; i++) {
    float voltage = batteryData.cellVoltage[i];

    voltageSamples[i][sampleIndex[i]] = voltage;

    sampleIndex[i] =
      (sampleIndex[i] + 1) % FILTER_WINDOW;

    if (sampleCount[i] < FILTER_WINDOW) {
      sampleCount[i]++;
    }

    float total = 0;

    for (int j = 0; j < sampleCount[i]; j++) {
      total += voltageSamples[i][j];
    }

    filteredVoltage[i] =
      total / sampleCount[i];
  }
}

void checkSensorAnomalies() {
  outOfRangeFault = false;
  suddenJumpFault = false;
  frozenSensorFault = false;

  loadTransientDetected = false;
  isolatedNoiseDetected = false;

  unsigned long now = millis();

  float changes[CELL_COUNT] = {0};
  int commonChangeCount = 0;

  // Calculate filtered voltage changes
  for (int i = 0; i < CELL_COUNT; i++) {
    float rawVoltage = batteryData.cellVoltage[i];

    if (rawVoltage < SENSOR_MIN_VOLTAGE ||
        rawVoltage > SENSOR_MAX_VOLTAGE) {
      outOfRangeFault = true;
    }

    if (cellSensorInitialized[i]) {
      changes[i] =
        filteredVoltage[i] - previousFilteredVoltage[i];

      if (changes[i] < 0) {
        changes[i] = -changes[i];
      }

      if (changes[i] > COMMON_CHANGE_THRESHOLD) {
        commonChangeCount++;
      }
    }

    if (now - lastSensorUpdateTime[i] >= SENSOR_FROZEN_MS) {
      frozenSensorFault = true;
    }
  }

  // Detect a common voltage change across multiple cells
  if (commonChangeCount >= (CELL_COUNT / 2)) {
    loadTransientDetected = true;
  }

  // Detect isolated sensor changes
  for (int i = 0; i < CELL_COUNT; i++) {
    if (cellSensorInitialized[i] &&
        changes[i] > ISOLATED_CHANGE_THRESHOLD &&
        !loadTransientDetected) {
      isolatedNoiseDetected = true;
      suddenJumpFault = true;
    }
  }

  // Update previous readings
  for (int i = 0; i < CELL_COUNT; i++) {
    previousFilteredVoltage[i] = filteredVoltage[i];
    previousCellVoltage[i] = filteredVoltage[i];
    cellSensorInitialized[i] = true;
  }

  sensorFaultActive =
    outOfRangeFault ||
    suddenJumpFault ||
    frozenSensorFault;
}

void updateProtectionSystem() {

  unsigned long now = millis();

  if (now - lastProtectionCheck < PROTECTION_CHECK_INTERVAL) {
    return;
  }

  lastProtectionCheck = now;

  bool faultDetected =
    batteryData.imbalanceWarning || sensorFaultActive;

  bool faultCleared =
    !sensorFaultActive &&
    batteryData.voltageImbalance <
    (batteryData.adaptiveLimit - 0.005);

  switch (protectionState) {

    case PROTECTION_NORMAL:

      if (faultDetected) {
        changeProtectionState(PROTECTION_FAULT_PENDING);
      }
      break;

    case PROTECTION_FAULT_PENDING:

      if (!faultDetected) {
        changeProtectionState(PROTECTION_NORMAL);
      }
      else if (now - stateStartTime >= FAULT_DEBOUNCE_MS) {
        changeProtectionState(PROTECTION_FAULT);
      }
      break;

    case PROTECTION_FAULT:

      if (faultCleared) {
        changeProtectionState(PROTECTION_RECOVERY);
      }
      break;

    case PROTECTION_RECOVERY:

      if (!faultCleared) {
        changeProtectionState(PROTECTION_FAULT);
      }
      else if (now - stateStartTime >= RECOVERY_WAIT_MS) {
        changeProtectionState(PROTECTION_NORMAL);
      }
      break;
  }
}
// ===== TASK 4: STRUCTURED FAULT STATE MACHINE =====

enum OperatingState {
  OP_NORMAL,
  OP_DEGRADED,
  OP_FAILSAFE,
  OP_SHUTDOWN
};

enum FaultID {
  NO_FAULT,
  CELL_FAULT,
  RELAY_FAULT,
  COMMUNICATION_FAULT,
  ADC_FAULT
};

OperatingState operatingState = OP_NORMAL;
FaultID currentFaultID = NO_FAULT;

bool communicationFault = false;

// Simulation input for relay feedback mismatch
bool simulateRelayMismatch = false;
bool relayFeedback = true;

unsigned long lastStateCheck = 0;
unsigned long failsafeRecoveryStart = 0;

const unsigned long STATE_CHECK_INTERVAL = 100;
const unsigned long RECOVERY_VERIFY_MS = 3000;

bool recoveryVerification = false;

// State names
const char* getOperatingStateName(int state) {
  switch (state) {
    case OP_NORMAL: return "NORMAL";
    case OP_DEGRADED: return "DEGRADED";
    case OP_FAILSAFE: return "FAILSAFE";
    case OP_SHUTDOWN: return "SHUTDOWN";
  }
  return "UNKNOWN";
}

// Fault names
const char* getFaultName(int fault) {
  switch (fault) {
    case NO_FAULT: return "NONE";
    case CELL_FAULT: return "CELL";
    case RELAY_FAULT: return "RELAY";
    case COMMUNICATION_FAULT: return "COMMUNICATION";
    case ADC_FAULT: return "ADC";
  }
  return "UNKNOWN";
}

// Structured transition log
void logStateTransition(
  int previousState,
  int newState,
  int fault
) {
  Serial.print("{\"timestamp_ms\":");
  Serial.print(millis());

  Serial.print(",\"previous_state\":\"");
  Serial.print(getOperatingStateName(previousState));

  Serial.print("\",\"new_state\":\"");
  Serial.print(getOperatingStateName(newState));

  Serial.print("\",\"fault_id\":\"");
  Serial.print(getFaultName(fault));

  Serial.println("\"}");
}

// Change operating state

 void changeOperatingState(
  int newState,
  int fault
) {
  if (operatingState == newState &&
      currentFaultID == fault) {
    return;
  }

  OperatingState previousState = operatingState;

  operatingState = (OperatingState)newState;
  currentFaultID = (FaultID)fault;

  if (newState != OP_NORMAL &&
      previousState != newState) {
    totalFaultCount++;
    Serial.print("Task 6 Fault Count: ");
    Serial.println(totalFaultCount);
  }

  if (previousState != newState) {
    logStateTransition(previousState, newState, fault);

    if (newState != OP_NORMAL) {
      if (Blynk.connected()) {
        Blynk.logEvent(
          "bms_fault",
          String("BMS Fault: ") +
          getOperatingStateName(newState) +
          " | " + getFaultName(fault)
        );
      } else {
        Serial.println("Blynk offline - fault event not sent");
      }
    }
  }
  else {
    Serial.print("{\"timestamp_ms\":");
    Serial.print(millis());
    Serial.print(",\"event\":\"FAULT_SOURCE_CHANGED\",\"state\":\"");
    Serial.print(getOperatingStateName(newState));
    Serial.print("\",\"fault_id\":\"");
    Serial.print(getFaultName(fault));
    Serial.println("\"}");
  }
}

// Main Task 4 state machine
void updateFaultStateMachine() {

  unsigned long now = millis();

  if (now - lastStateCheck < STATE_CHECK_INTERVAL) {
    return;
  }

  lastStateCheck = now;

  // Simulated relay feedback
  relayFeedback = simulateRelayMismatch
                    ? !relayCommand
                    : relayCommand;

  bool relayMismatch =
    relayFeedback != relayCommand;

  // Determine fault source and required state
  OperatingState requestedState = OP_NORMAL;
  FaultID detectedFault = NO_FAULT;

  if (outOfRangeFault) {
    requestedState = OP_SHUTDOWN;
    detectedFault = CELL_FAULT;
  }
  else if (frozenSensorFault || suddenJumpFault) {
    requestedState = OP_FAILSAFE;
    detectedFault = ADC_FAULT;
  }
  else if (relayMismatch) {
    requestedState = OP_FAILSAFE;
    detectedFault = RELAY_FAULT;
  }
  else if (communicationFault) {
    requestedState = OP_DEGRADED;
    detectedFault = COMMUNICATION_FAULT;
  }
  else if (batteryData.imbalanceWarning ||
           isolatedNoiseDetected) {
    requestedState = OP_DEGRADED;
    detectedFault = CELL_FAULT;
  }

  // SHUTDOWN remains latched until manually reset
  if (operatingState == OP_SHUTDOWN) {
    currentFaultID = detectedFault == NO_FAULT
                       ? CELL_FAULT
                       : detectedFault;
    return;
  }

  // Immediate SHUTDOWN transition
  if (requestedState == OP_SHUTDOWN) {
    recoveryVerification = false;
    changeOperatingState(OP_SHUTDOWN, detectedFault);
    return;
  }

  // Immediate FAILSAFE transition
  if (requestedState == OP_FAILSAFE) {
    recoveryVerification = false;
    changeOperatingState(OP_FAILSAFE, detectedFault);
    return;
  }

  // Verify recovery before leaving FAILSAFE
  if (operatingState == OP_FAILSAFE) {

    if (!recoveryVerification) {
      recoveryVerification = true;
      failsafeRecoveryStart = now;

      Serial.println(
        "{\"event\":\"RECOVERY_VERIFICATION_STARTED\"}"
      );
      return;
    }

    if (now - failsafeRecoveryStart < RECOVERY_VERIFY_MS) {
      return;
    }

    recoveryVerification = false;

    Serial.println(
      "{\"event\":\"RECOVERY_VERIFICATION_PASSED\"}"
    );
  }

  // NORMAL or DEGRADED operation
  changeOperatingState(requestedState, detectedFault);
}
// ===== TASK 3: LCD DISPLAY ENGINE =====

const unsigned long LCD_REFRESH_MS = 500;
const unsigned long PAGE_ROTATION_MS = 3000;

unsigned long lastLCDRefresh = 0;
unsigned long lastPageChange = 0;

int currentPage = 0;

bool faultScreenLatched = false;

char previousLCD[2][17] = {
  "                ",
  "                "
};

char currentLCD[2][17];

void updateLCDLine(int row, const char* message) {
  char newLine[17];
  snprintf(newLine, sizeof(newLine), "%-16.16s", message);

  for (int col = 0; col < 16; col++) {
    if (previousLCD[row][col] != newLine[col]) {
      lcd.setCursor(col, row);
      lcd.print(newLine[col]);
      previousLCD[row][col] = newLine[col];
    }
  }
}

void renderLCD() {
  unsigned long now = millis();

  bool activeFault =
  sensorFaultActive ||
  protectionState == PROTECTION_FAULT;

  if (activeFault || protectionState == PROTECTION_FAULT) {
    faultScreenLatched = true;
  }

  // Rotate pages without delay()
  if (!faultScreenLatched &&
      now - lastPageChange >= PAGE_ROTATION_MS) {
    lastPageChange = now;
    currentPage = (currentPage + 1) % 3;
  }

  if (now - lastLCDRefresh < LCD_REFRESH_MS) return;
  lastLCDRefresh = now;

  char line1[17];
  char line2[17];

  if (faultScreenLatched) {
    snprintf(line1, sizeof(line1), "!! BMS FAULT !!");
    snprintf(line2, sizeof(line2), "Check Serial");
  }
  else {
    switch (currentPage) {

      case 0:
        snprintf(line1, sizeof(line1), "BATTERY STATUS");
        snprintf(line2, sizeof(line2), "Min:%.2f Max:%.2f",
                 batteryData.minimumVoltage,
                 batteryData.maximumVoltage);
        break;

      case 1:
        snprintf(line1, sizeof(line1), "SYSTEM STATUS");
        snprintf(line2, sizeof(line2), "Relay:%s",
                 relayCommand ? "ON" : "OFF");
        break;

      case 2:
        snprintf(line1, sizeof(line1), "BMS TELEMETRY");
        snprintf(line2, sizeof(line2), "SoC:%.0f%% Imb:%.2f",
                 batteryData.stateOfCharge,
                 batteryData.voltageImbalance);
        break;
    }
  }

  updateLCDLine(0, line1);
  updateLCDLine(1, line2);
}
void sendBlynkTelemetry() {

  Blynk.virtualWrite(V0, batteryData.cellVoltage[0]);
  Blynk.virtualWrite(V1, batteryData.cellVoltage[1]);
  Blynk.virtualWrite(V2, batteryData.cellVoltage[2]);
  Blynk.virtualWrite(V3, batteryData.cellVoltage[3]);
  Blynk.virtualWrite(V4, batteryData.cellVoltage[4]);
  Blynk.virtualWrite(V5, batteryData.cellVoltage[5]);
  Blynk.virtualWrite(V6, batteryData.cellVoltage[6]);
  Blynk.virtualWrite(V7, batteryData.cellVoltage[7]);
  Blynk.virtualWrite(V8, batteryData.cellVoltage[8]);
  Blynk.virtualWrite(V9, batteryData.cellVoltage[9]);
  Blynk.virtualWrite(V10, batteryData.cellVoltage[10]);
  Blynk.virtualWrite(V11, batteryData.cellVoltage[11]);
  Blynk.virtualWrite(V12, batteryData.cellVoltage[12]);
  Blynk.virtualWrite(V13, batteryData.cellVoltage[13]);
  Blynk.virtualWrite(V14, batteryData.cellVoltage[14]);
  Blynk.virtualWrite(V15, batteryData.cellVoltage[15]);

  Blynk.virtualWrite(V16, batteryData.weakestCell);
  Blynk.virtualWrite(V17, batteryData.strongestCell);
  Blynk.virtualWrite(V18, relayCommand ? 1 : 0);

  int faultState = 0;
  if (operatingState == OP_DEGRADED) faultState = 1;
  if (operatingState == OP_FAILSAFE) faultState = 2;
  if (operatingState == OP_SHUTDOWN) faultState = 3;

  Blynk.virtualWrite(V19, faultState);
  Blynk.virtualWrite(V20, WiFi.RSSI());
  Blynk.virtualWrite(V21, 0);
  Blynk.virtualWrite(V22, 0);
  Blynk.virtualWrite(V23, batteryData.voltageImbalance);
  Blynk.virtualWrite(V24, batteryData.stateOfCharge);
  Serial.print("V24 SoC sent: ");
Serial.println(batteryData.stateOfCharge);

  Serial.println("Blynk telemetry sent");
  Blynk.virtualWrite(V20, WiFi.RSSI());
  Blynk.virtualWrite(V21, queueCount);
}
void storeTelemetryEvent() {
  if (queueCount >= TELEMETRY_QUEUE_SIZE) {
    Serial.println("Telemetry queue full!");

    return;
  }

  telemetryQueue[queueTail].voltage =
      batteryData.voltageImbalance;

  telemetryQueue[queueTail].weakestCell =
      batteryData.weakestCell;

  telemetryQueue[queueTail].strongestCell =
      batteryData.strongestCell;

  telemetryQueue[queueTail].relayStatus =
      relayCommand ? 1 : 0;

  telemetryQueue[queueTail].faultState =
      (operatingState == OP_DEGRADED) ? 1 :
      (operatingState == OP_FAILSAFE) ? 2 :
      (operatingState == OP_SHUTDOWN) ? 3 : 0;

  queueTail = (queueTail + 1) % TELEMETRY_QUEUE_SIZE;
  queueCount++;

  Serial.print("Event stored. Queue depth: ");
  Serial.println(queueCount);
}
void sendQueuedEvent() {
  if (!Blynk.connected() || queueCount == 0) {
    return;
  }

  TelemetryEvent event = telemetryQueue[queueHead];

  Blynk.virtualWrite(V23, event.voltage);
  Blynk.virtualWrite(V16, event.weakestCell);
  Blynk.virtualWrite(V17, event.strongestCell);
  Blynk.virtualWrite(V18, event.relayStatus);
  Blynk.virtualWrite(V19, event.faultState);
  Blynk.virtualWrite(V22, 1);

  queueHead = (queueHead + 1) % TELEMETRY_QUEUE_SIZE;
  queueCount--;
  Serial.print("Remaining queue depth: ");
Serial.println(queueCount);

  Blynk.virtualWrite(V21, queueCount);

  Serial.println("Queued event transmitted");
}
void checkTelemetryEvents() {
  int faultState = 0;

  if (operatingState == OP_DEGRADED) faultState = 1;
  if (operatingState == OP_FAILSAFE) faultState = 2;
  if (operatingState == OP_SHUTDOWN) faultState = 3;

  int relayStatus = relayCommand ? 1 : 0;

  bool voltageChanged =
      fabs(batteryData.voltageImbalance - lastSentImbalance)
      >= VOLTAGE_CHANGE_THRESHOLD;

  bool faultChanged = faultState != lastSentFaultState;
  bool relayChanged = relayStatus != lastSentRelayStatus;

  if (voltageChanged || faultChanged || relayChanged) {

  storeTelemetryEvent();

  lastSentImbalance = batteryData.voltageImbalance;
  lastSentFaultState = faultState;
  lastSentRelayStatus = relayStatus;

  
  Serial.println("Meaningful telemetry event detected");
}
}
void setup() {
  Serial.begin(115200);
  systemStartTime = millis();
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, pass);
  Blynk.config(BLYNK_AUTH_TOKEN);
  Blynk.connect(5000);
  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();

  initializeBattery();
  analyseBattery();

  lcd.clear();
  Serial.println("BMS TASK 3 STARTED");
  Serial.println("Protection System Initialized");
}
void loop() {
  Blynk.run();
  // Automatic non-blocking Wi-Fi reconnection
if (WiFi.status() != WL_CONNECTED) {
  if (millis() - lastWiFiRetry >= WIFI_RETRY_INTERVAL) {
    lastWiFiRetry = millis();
    WiFi.begin(ssid, pass);
    Serial.println("WiFi reconnect attempt");
  }
}

// Automatic non-blocking Blynk reconnection
else if (!Blynk.connected()) {
  if (millis() - lastBlynkRetry >= BLYNK_RETRY_INTERVAL) {
    lastBlynkRetry = millis();
    Blynk.connect(100);
    Serial.println("Blynk reconnect attempt");
  }
}
  
  
  

  if (millis() - previousUpdate >= 2000) {
    previousUpdate = millis();

    unsigned long startTime = micros();
    Serial.print("Task 4 State: ");
Serial.println(getOperatingStateName(operatingState));

Serial.print("Task 4 Fault ID: ");
Serial.println(getFaultName(currentFaultID));

Serial.print("Relay Feedback: ");
Serial.println(relayFeedback ? "ON" : "OFF");

    analyseBattery();
    updateNoiseFilter();
    
    Serial.print("Filtered Cell 1 Voltage: ");
Serial.println(filteredVoltage[0], 3);

Serial.print("Filtered Cell 2 Voltage: ");
Serial.println(filteredVoltage[1], 3);

    checkSensorAnomalies();
    Serial.print("Out of range fault: ");
Serial.println(outOfRangeFault ? "YES" : "NO");

Serial.print("Sudden jump fault: ");
Serial.println(suddenJumpFault ? "YES" : "NO");

Serial.print("Frozen sensor fault: ");
Serial.println(frozenSensorFault ? "YES" : "NO");

Serial.print("Sensor fault active: ");
Serial.println(sensorFaultActive ? "YES" : "NO");
Serial.print("Common load transient: ");
Serial.println(loadTransientDetected ? "YES" : "NO");

Serial.print("Isolated sensor noise: ");
Serial.println(isolatedNoiseDetected ? "YES" : "NO");

    unsigned long executionTime =
      micros() - startTime;

    printBatteryData();

    Serial.print("Analysis execution time: ");
    Serial.print(executionTime);
    Serial.println(" microseconds");

    updateSimulatedCells();
   if (millis() - lastBlynkUpdate >= BLYNK_UPDATE_INTERVAL) {
  lastBlynkUpdate = millis();

  if (Blynk.connected()) {
    sendBlynkTelemetry();
  }
}
}

  // Check protection system without blocking
  updateProtectionSystem();

// Task 4
updateFaultStateMachine();
updateAnalyticsDashboard();
checkTelemetryEvents();

if (Blynk.connected() && queueCount > 0) {
  sendQueuedEvent();
}

// Task 3
renderLCD();

// Manual LCD fault acknowledgement
// Task 4: Serial commands
if (Serial.available()) {
  char command = Serial.read();
  if (command == 'o') {
  Blynk.disconnect();
  Serial.println("TEST: BLYNK OFFLINE");
}
else if (command == 'n' || command == 'N') {
  Serial.println("TEST: BLYNK ONLINE REQUESTED");

  bool connected = Blynk.connect(5000);

  if (connected) {
    Serial.println("BLYNK RECONNECTED");
  } else {
    Serial.println("BLYNK RECONNECT FAILED");
  }
}

  // Toggle simulated relay mismatch
  // Toggle simulated relay mismatch
if (command == 'm' || command == 'M') {
  simulateRelayMismatch = !simulateRelayMismatch;

  Serial.print("Relay mismatch simulation: ");
  Serial.println(simulateRelayMismatch ? "ON" : "OFF");
}

// ADD THIS BLOCK HERE
else if (command == 's' || command == 'S') {
  batteryData.cellVoltage[0] = 4.5;
  Serial.println("TEST: OUT-OF-RANGE CELL VALUE INJECTED");
}
else if (command == 'a' || command == 'A') {
  simulateFrozenSensor = true;
  Serial.println("TEST: ADC FROZEN SENSOR SIMULATED");
}
// Clear simulated frozen ADC sensor
  else if (command == 'r' || command == 'R') {
    simulateFrozenSensor = false;

    // Restart sensor update tracking
    lastSensorUpdateTime[0] = millis();

    Serial.println("TEST: ADC FROZEN SENSOR CLEARED");
  }


// Clear LCD fault screen
else if ((command == 'c' || command == 'C') &&
         !sensorFaultActive &&
         !batteryData.imbalanceWarning &&
         protectionState == PROTECTION_NORMAL) {

  faultScreenLatched = false;
  currentPage = 0;
  lastPageChange = millis();

  Serial.println("LCD FAULT SCREEN CLEARED");
}
}
}

// ===== TASK 6: COMPOSITE RISK SCORE =====

float calculateRiskScore() {

  float imbalanceRisk =
    (batteryData.voltageImbalance / 0.10) * 40.0;

  float faultRisk = totalFaultCount * 5.0;

  float socRisk =
    (100.0 - batteryData.stateOfCharge) * 0.25;

  float stateRisk = 0;

  switch (operatingState) {
    case OP_NORMAL: stateRisk = 0; break;
    case OP_DEGRADED: stateRisk = 15; break;
    case OP_FAILSAFE: stateRisk = 30; break;
    case OP_SHUTDOWN: stateRisk = 40; break;
  }

  float score =
    imbalanceRisk + faultRisk + socRisk + stateRisk;

  if (score > 100) score = 100;
  if (score < 0) score = 0;

  return score;
}
// ===== TASK 6: ANALYTICS DASHBOARD =====

void updateAnalyticsDashboard() {

  if (millis() - lastAnalyticsUpdate < ANALYTICS_INTERVAL) {
    return;
  }

  lastAnalyticsUpdate = millis();

  batteryRiskScore = calculateRiskScore();

  unsigned long uptimeMinutes =
    (millis() - systemStartTime) / 60000UL;


  String healthStatus;

  if (batteryRiskScore < 25) {
    healthStatus = "HEALTHY";
  }
  else if (batteryRiskScore < 50) {
    healthStatus = "WARNING";
  }
  else if (batteryRiskScore < 75) {
    healthStatus = "CRITICAL";
  }
  else {
    healthStatus = "DANGER";
  }

  if (Blynk.connected()) {

    Blynk.virtualWrite(V25, (int)batteryRiskScore);
    Blynk.virtualWrite(V26, totalFaultCount);
    Blynk.virtualWrite(V27, (float)uptimeMinutes);
    Blynk.virtualWrite(V28, healthStatus);
    Blynk.virtualWrite(V29, getMaintenanceAdvice());
    Blynk.virtualWrite(V30, getOperatingStateName(operatingState));
    // Historical graph data

  }

  Serial.println("===== TASK 6 ANALYTICS =====");
  Serial.print("Risk Score: ");
  Serial.println(batteryRiskScore);
  Serial.print("Fault Count: ");
  Serial.println(totalFaultCount);
  Serial.print("Uptime (minutes): ");
  Serial.println(uptimeMinutes);
  Serial.print("Battery Health: ");
  Serial.println(healthStatus);
}
String getMaintenanceAdvice() {

  if (operatingState == OP_SHUTDOWN) {
    return "STOP: Inspect cell fault";
  }
  else if (operatingState == OP_FAILSAFE) {
    return "URGENT: Check sensors";
  }
  else if (operatingState == OP_DEGRADED) {
    return "WARNING: Check battery";
  }
  else if (batteryData.imbalanceWarning) {
    return "Balance cells";
  }
  else {
    return "Battery operating normally";
  }
}
