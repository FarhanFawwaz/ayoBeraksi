#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <LiquidCrystal_I2C.h>
#include "Kalman.h"

// Hardware objects
Adafruit_MPU6050 mpu;
LiquidCrystal_I2C lcd(0x27, 20, 4);  // Address 0x27, 20x4 LCD

// Kalman filters
Kalman kalmanX;
Kalman kalmanY;
Kalman kalmanZ;

// State machine
enum SystemState {
  STATE_INIT,
  STATE_AXIS_CALIBRATION,
  STATE_BREATH_CALIBRATION,
  STATE_MONITORING,
  STATE_RESULT
};
SystemState currentState = STATE_INIT;

// Pattern analysis structure
struct AxisPattern {
  char axis;
  float variance;
  float mean;
  float peak_positive;
  float peak_negative;
  float amplitude;
  bool has_positive;
  bool has_negative;
  int breath_cycles;
  String pattern_type;
};

AxisPattern patternX, patternY, patternZ;
AxisPattern dominantPattern;

// Data buffers
#define PATTERN_BUFFER_SIZE 1500
float bufferX[PATTERN_BUFFER_SIZE];
float bufferY[PATTERN_BUFFER_SIZE];
float bufferZ[PATTERN_BUFFER_SIZE];
int bufferIndex = 0;

// Sensor data
float sensorValue = 0;
float sensorValue_filtered = 0;

// Baseline and threshold
float baseline = 0;
float upper_threshold = 0;
float lower_threshold = 0;

// Breath detection
int breathCount = 0;
bool isPeakDetected = false;
unsigned long lastPeakTime = 0;

// Timing
unsigned long stateStartTime = 0;
unsigned long monitoringStartTime = 0;
uint32_t timer;

// Moving average
#define MOVING_AVG_SIZE 5
float movingAvgBuffer[MOVING_AVG_SIZE];
int movingAvgIndex = 0;
float movingAvgSum = 0;

// Constants
#define AXIS_CALIB_DURATION 10000
#define BREATH_CALIB_DURATION 15000
#define MONITORING_DURATION 60000
#define MIN_PEAK_INTERVAL 500
#define THRESHOLD_MULTIPLIER 0.35

// Forward declarations
void printHeader();
void handleAxisCalibration(sensors_event_t &a, float dt);
void handleBreathCalibration(sensors_event_t &a, float dt);
void handleMonitoring(sensors_event_t &a, sensors_event_t &temp, float dt);
void handleResult();
void analyzeAxisPattern(float* buffer, int bufferSize, AxisPattern &pattern, char axisName);
void detectBreathCycles(float* buffer, int bufferSize, AxisPattern &pattern);
void selectDominantPattern();
void printPatternAnalysis();

// LCD Functions
void lcdInit();
void lcdShowBoot();
void lcdShowAxisCalibration(int remaining, int samples);
void lcdShowAxisResult(char axis, String pattern);
void lcdShowBreathCalibration(int remaining, float value);
void lcdShowBreathResult(char axis, float amplitude);
void lcdShowMonitoring(int seconds, int breaths, float rr, String status);
void lcdShowResult(int breaths, float rr, String diagnosis);

void setup() {
  Serial.begin(115200);
  
  while (!Serial) {
    delay(10);
  }
  
  // Inisialisasi LCD
  lcdInit();
  lcdShowBoot();
  
  printHeader();

  Wire.begin(21, 22);
  
  if (!mpu.begin()) {
    Serial.println("ERROR: MPU6050 not found!");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("ERROR: MPU6050");
    lcd.setCursor(0, 1);
    lcd.print("not found!");
    while (1) delay(10);
  }

  mpu.setAccelerometerRange(MPU6050_RANGE_2_G);
  mpu.setGyroRange(MPU6050_RANGE_250_DEG);
  mpu.setFilterBandwidth(MPU6050_BAND_5_HZ);

  kalmanX.setAngle(0);
  kalmanY.setAngle(0);
  kalmanZ.setAngle(0);

  for (int i = 0; i < MOVING_AVG_SIZE; i++) {
    movingAvgBuffer[i] = 0;
  }

  timer = micros();
  delay(2000);
  
  currentState = STATE_AXIS_CALIBRATION;
  stateStartTime = millis();
  bufferIndex = 0;
  
  Serial.println("\n╔════════════════════════════════════════════╗");
  Serial.println("║  TAHAP 1: KALIBRASI AXIS (10 detik)       ║");
  Serial.println("║  Bernapas normal, jangan bergerak          ║");
  Serial.println("╚════════════════════════════════════════════╝\n");
}

void loop() {
  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);

  float dt = (float)(micros() - timer) / 1000000.0;
  timer = micros();

  switch (currentState) {
    case STATE_AXIS_CALIBRATION:
      handleAxisCalibration(a, dt);
      break;
      
    case STATE_BREATH_CALIBRATION:
      handleBreathCalibration(a, dt);
      break;
      
    case STATE_MONITORING:
      handleMonitoring(a, temp, dt);
      break;
      
    case STATE_RESULT:
      handleResult();
      break;
      
    default:
      break;
  }

  delay(10);
}

// ============= LCD FUNCTIONS =============
void lcdInit() {
  lcd.init();
  lcd.backlight();
  lcd.clear();
}

void lcdShowBoot() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("  SISTEM DETEKSI");
  lcd.setCursor(0, 1);
  lcd.print("    PNEUMONIA");
  lcd.setCursor(0, 2);
  lcd.print("  Anak 5-6 Tahun");
  lcd.setCursor(0, 3);
  lcd.print("  Initializing...");
}

void lcdShowAxisCalibration(int remaining, int samples) {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("TAHAP 1: KALIBRASI");
  lcd.setCursor(0, 1);
  lcd.print("Menganalisis axis...");
  lcd.setCursor(0, 2);
  lcd.print("Sisa: ");
  lcd.print(remaining);
  lcd.print(" detik");
  lcd.setCursor(0, 3);
  lcd.print("Samples: ");
  lcd.print(samples);
}

void lcdShowAxisResult(char axis, String pattern) {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("HASIL KALIBRASI 1");
  lcd.setCursor(0, 1);
  lcd.print("Axis Dominan: ");
  lcd.print(axis);
  lcd.setCursor(0, 2);
  lcd.print("Pattern:");
  lcd.setCursor(0, 3);
  lcd.print(pattern);
  delay(3000);
}

void lcdShowBreathCalibration(int remaining, float value) {
  static unsigned long lastUpdate = 0;
  if (millis() - lastUpdate < 1000) return;
  lastUpdate = millis();
  
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("TAHAP 2: KALIBRASI");
  lcd.setCursor(0, 1);
  lcd.print("Pola Pernapasan");
  lcd.setCursor(0, 2);
  lcd.print("Sisa: ");
  lcd.print(remaining);
  lcd.print(" detik");
  lcd.setCursor(0, 3);
  lcd.print("Nilai: ");
  lcd.print(value, 3);
}

void lcdShowBreathResult(char axis, float amplitude) {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("HASIL KALIBRASI 2");
  lcd.setCursor(0, 1);
  lcd.print("Axis: ");
  lcd.print(axis);
  lcd.setCursor(0, 2);
  lcd.print("Amplitude: ");
  lcd.setCursor(0, 3);
  lcd.print(amplitude, 3);
  lcd.print(" m/s2");
  delay(3000);
}

void lcdShowMonitoring(int seconds, int breaths, float rr, String status) {
  static unsigned long lastUpdate = 0;
  if (millis() - lastUpdate < 500) return;
  lastUpdate = millis();
  
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("MONITORING: ");
  lcd.print(seconds);
  lcd.print("s");
  lcd.setCursor(0, 1);
  lcd.print("Napas: ");
  lcd.print(breaths);
  lcd.print(" kali");
  lcd.setCursor(0, 2);
  lcd.print("RR: ");
  lcd.print(rr, 1);
  lcd.print(" bpm");
  lcd.setCursor(0, 3);
  lcd.print(status);
}

void lcdShowResult(int breaths, float rr, String diagnosis) {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("=== HASIL AKHIR ===");
  lcd.setCursor(0, 1);
  lcd.print("Napas: ");
  lcd.print(breaths);
  lcd.print(" kali");
  lcd.setCursor(0, 2);
  lcd.print("RR: ");
  lcd.print(rr, 0);
  lcd.print(" bpm");
  lcd.setCursor(0, 3);
  lcd.print(diagnosis);
}

void printHeader() {
  Serial.println("\n╔════════════════════════════════════════════════════╗");
  Serial.println("║   SISTEM DETEKSI PNEUMONIA PADA ANAK 5-6 TAHUN    ║");
  Serial.println("║    Berbasis MPU6050 - Pattern Learning System      ║");
  Serial.println("╚════════════════════════════════════════════════════╝");
  Serial.println("\nSistem akan melalui 3 tahap:");
  Serial.println("  1. Kalibrasi Axis & Analisis Pola (10 detik)");
  Serial.println("  2. Kalibrasi Pernapasan Mendalam (15 detik)");
  Serial.println("  3. Monitoring & Diagnosis (60 detik)");
  Serial.println("\nSistem akan mempelajari:");
  Serial.println("  ✓ Arah pergerakan (positif/negatif)");
  Serial.println("  ✓ Pola unidirectional atau bidirectional");
  Serial.println("  ✓ Amplitude dan baseline unik pasien");
  Serial.println("\nPastikan:");
  Serial.println("  ✓ Sensor terpasang di diafragma");
  Serial.println("  ✓ Pasien bernapas normal selama kalibrasi");
  Serial.println("  ✓ Jangan bergerak atau berbicara\n");
}

// ============= AXIS CALIBRATION =============
void handleAxisCalibration(sensors_event_t &a, float dt) {
  float filteredX = kalmanX.getAngle(a.acceleration.x, 0, dt);
  float filteredY = kalmanY.getAngle(a.acceleration.y, 0, dt);
  float filteredZ = kalmanZ.getAngle(a.acceleration.z - 9.8, 0, dt);
  
  if (bufferIndex < PATTERN_BUFFER_SIZE) {
    bufferX[bufferIndex] = filteredX;
    bufferY[bufferIndex] = filteredY;
    bufferZ[bufferIndex] = filteredZ;
    bufferIndex++;
  }
  
  static unsigned long lastPrint = 0;
  if (millis() - lastPrint >= 1000) {
    int elapsed = (millis() - stateStartTime) / 1000;
    int remaining = 10 - elapsed;
    
    // Update LCD
    lcdShowAxisCalibration(remaining, bufferIndex);
    
    // Update Serial
    Serial.print("📊 Mengumpulkan data... ");
    Serial.print(remaining);
    Serial.print(" detik | Samples: ");
    Serial.println(bufferIndex);
    
    lastPrint = millis();
  }
  
  if (millis() - stateStartTime >= AXIS_CALIB_DURATION) {
    Serial.println("\n🔍 Menganalisis pola pernapasan...\n");
    
    analyzeAxisPattern(bufferX, bufferIndex, patternX, 'X');
    analyzeAxisPattern(bufferY, bufferIndex, patternY, 'Y');
    analyzeAxisPattern(bufferZ, bufferIndex, patternZ, 'Z');
    
    detectBreathCycles(bufferX, bufferIndex, patternX);
    detectBreathCycles(bufferY, bufferIndex, patternY);
    detectBreathCycles(bufferZ, bufferIndex, patternZ);
    
    selectDominantPattern();
    printPatternAnalysis();
    
    // Show result on LCD
    lcdShowAxisResult(dominantPattern.axis, dominantPattern.pattern_type);
    
    bufferIndex = 0;
    currentState = STATE_BREATH_CALIBRATION;
    stateStartTime = millis();
    
    Serial.println("\n╔════════════════════════════════════════════╗");
    Serial.println("║ TAHAP 2: KALIBRASI PERNAPASAN (15 detik)  ║");
    Serial.println("║ Bernapas normal untuk finalisasi threshold║");
    Serial.println("╚════════════════════════════════════════════╝\n");
  }
}

void analyzeAxisPattern(float* buffer, int bufferSize, AxisPattern &pattern, char axisName) {
  pattern.axis = axisName;
  
  float sum = 0;
  float sumSquares = 0;
  pattern.peak_positive = -9999;
  pattern.peak_negative = 9999;
  
  for (int i = 0; i < bufferSize; i++) {
    float val = buffer[i];
    sum += val;
    sumSquares += val * val;
    
    if (val > pattern.peak_positive) pattern.peak_positive = val;
    if (val < pattern.peak_negative) pattern.peak_negative = val;
  }
  
  pattern.mean = sum / bufferSize;
  pattern.variance = (sumSquares / bufferSize) - (pattern.mean * pattern.mean);
  
  float threshold_positive = pattern.mean + (pattern.variance * 0.5);
  float threshold_negative = pattern.mean - (pattern.variance * 0.5);
  
  int count_positive = 0;
  int count_negative = 0;
  
  for (int i = 0; i < bufferSize; i++) {
    if (buffer[i] > threshold_positive) count_positive++;
    if (buffer[i] < threshold_negative) count_negative++;
  }
  
  pattern.has_positive = (count_positive > 10);
  pattern.has_negative = (count_negative > 10);
  
  if (pattern.has_positive && pattern.has_negative) {
    pattern.pattern_type = "Bidirectional";
    pattern.amplitude = (pattern.peak_positive - pattern.peak_negative) / 2.0;
  } else if (pattern.has_positive) {
    pattern.pattern_type = "Unidirectional+";
    pattern.amplitude = pattern.peak_positive - pattern.mean;
  } else if (pattern.has_negative) {
    pattern.pattern_type = "Unidirectional-";
    pattern.amplitude = pattern.mean - pattern.peak_negative;
  } else {
    pattern.pattern_type = "Static";
    pattern.amplitude = 0;
  }
}

void detectBreathCycles(float* buffer, int bufferSize, AxisPattern &pattern) {
  if (pattern.variance < 0.001) {
    pattern.breath_cycles = 0;
    return;
  }
  
  int cycles = 0;
  bool inPeak = false;
  float threshold = pattern.mean + (pattern.amplitude * 0.3);
  
  for (int i = 10; i < bufferSize - 10; i++) {
    if (!inPeak && buffer[i] > threshold) {
      int sustained = 0;
      for (int j = i; j < i + 5 && j < bufferSize; j++) {
        if (buffer[j] > threshold) sustained++;
      }
      if (sustained >= 3) {
        cycles++;
        inPeak = true;
        i += 30;
      }
    } else if (inPeak && buffer[i] < pattern.mean) {
      inPeak = false;
    }
  }
  
  pattern.breath_cycles = cycles;
}

void selectDominantPattern() {
  float scoreX = patternX.variance * patternX.breath_cycles;
  float scoreY = patternY.variance * patternY.breath_cycles;
  float scoreZ = patternZ.variance * patternZ.breath_cycles;
  
  float maxScore = scoreX;
  dominantPattern = patternX;
  
  if (scoreY > maxScore) {
    maxScore = scoreY;
    dominantPattern = patternY;
  }
  if (scoreZ > maxScore) {
    maxScore = scoreZ;
    dominantPattern = patternZ;
  }
  
  if (maxScore < 0.001) {
    if (patternX.variance > patternY.variance && patternX.variance > patternZ.variance) {
      dominantPattern = patternX;
    } else if (patternY.variance > patternZ.variance) {
      dominantPattern = patternY;
    } else {
      dominantPattern = patternZ;
    }
  }
}

void printPatternAnalysis() {
  Serial.println("╔════════════════════════════════════════════╗");
  Serial.println("║       HASIL ANALISIS POLA PERNAPASAN      ║");
  Serial.println("╚════════════════════════════════════════════╝\n");
  
  Serial.println("📈 X-AXIS:");
  Serial.print("   Variance: "); Serial.println(patternX.variance, 4);
  Serial.print("   Pattern: "); Serial.println(patternX.pattern_type);
  Serial.print("   Breath Cycles: "); Serial.println(patternX.breath_cycles);
  
  Serial.println("\n📈 Y-AXIS:");
  Serial.print("   Variance: "); Serial.println(patternY.variance, 4);
  Serial.print("   Pattern: "); Serial.println(patternY.pattern_type);
  Serial.print("   Breath Cycles: "); Serial.println(patternY.breath_cycles);
  
  Serial.println("\n📈 Z-AXIS:");
  Serial.print("   Variance: "); Serial.println(patternZ.variance, 4);
  Serial.print("   Pattern: "); Serial.println(patternZ.pattern_type);
  Serial.print("   Breath Cycles: "); Serial.println(patternZ.breath_cycles);
  
  Serial.println("\n🎯 DOMINANT PATTERN:");
  Serial.print("   >>> AXIS: "); Serial.print(dominantPattern.axis); Serial.println(" <<<");
  Serial.print("   Type: "); Serial.println(dominantPattern.pattern_type);
  Serial.print("   Amplitude: "); Serial.print(dominantPattern.amplitude, 3); Serial.println(" m/s²\n");
}

// ============= BREATH CALIBRATION =============
void handleBreathCalibration(sensors_event_t &a, float dt) {
  float rawValue = 0;
  if (dominantPattern.axis == 'X') {
    rawValue = a.acceleration.x;
    sensorValue_filtered = kalmanX.getAngle(rawValue, 0, dt);
  } else if (dominantPattern.axis == 'Y') {
    rawValue = a.acceleration.y;
    sensorValue_filtered = kalmanY.getAngle(rawValue, 0, dt);
  } else {
    rawValue = a.acceleration.z - 9.8;
    sensorValue_filtered = kalmanZ.getAngle(rawValue, 0, dt);
  }
  
  movingAvgSum -= movingAvgBuffer[movingAvgIndex];
  movingAvgBuffer[movingAvgIndex] = sensorValue_filtered;
  movingAvgSum += sensorValue_filtered;
  movingAvgIndex = (movingAvgIndex + 1) % MOVING_AVG_SIZE;
  float smoothValue = movingAvgSum / MOVING_AVG_SIZE;
  
  if (bufferIndex < PATTERN_BUFFER_SIZE) {
    if (dominantPattern.axis == 'X') {
      bufferX[bufferIndex] = smoothValue;
    } else if (dominantPattern.axis == 'Y') {
      bufferY[bufferIndex] = smoothValue;
    } else {
      bufferZ[bufferIndex] = smoothValue;
    }
    bufferIndex++;
  }
  
  static unsigned long lastPrint = 0;
  if (millis() - lastPrint >= 1000) {
    int elapsed = (millis() - stateStartTime) / 1000;
    int remaining = 15 - elapsed;
    
    // Update LCD
    lcdShowBreathCalibration(remaining, smoothValue);
    
    // Update Serial
    Serial.print("🔄 Kalibrasi mendalam... ");
    Serial.print(remaining);
    Serial.print(" detik | Nilai: ");
    Serial.println(smoothValue, 3);
    
    lastPrint = millis();
  }
  
  if (millis() - stateStartTime >= BREATH_CALIB_DURATION) {
    AxisPattern finalPattern;
    if (dominantPattern.axis == 'X') {
      analyzeAxisPattern(bufferX, bufferIndex, finalPattern, 'X');
    } else if (dominantPattern.axis == 'Y') {
      analyzeAxisPattern(bufferY, bufferIndex, finalPattern, 'Y');
    } else {
      analyzeAxisPattern(bufferZ, bufferIndex, finalPattern, 'Z');
    }
    
    baseline = finalPattern.mean;
    
    if (finalPattern.pattern_type == "Bidirectional") {
      upper_threshold = baseline + (finalPattern.amplitude * THRESHOLD_MULTIPLIER);
      lower_threshold = baseline - (finalPattern.amplitude * THRESHOLD_MULTIPLIER);
    } else if (finalPattern.pattern_type == "Unidirectional+") {
      upper_threshold = baseline + (finalPattern.amplitude * THRESHOLD_MULTIPLIER);
      lower_threshold = baseline - (finalPattern.amplitude * 0.1);
    } else if (finalPattern.pattern_type == "Unidirectional-") {
      upper_threshold = baseline + (finalPattern.amplitude * 0.1);
      lower_threshold = baseline - (finalPattern.amplitude * THRESHOLD_MULTIPLIER);
    } else {
      upper_threshold = baseline + 0.2;
      lower_threshold = baseline - 0.2;
    }
    
    Serial.println("\n╔════════════════════════════════════════════╗");
    Serial.println("║      HASIL KALIBRASI FINAL                 ║");
    Serial.println("╚════════════════════════════════════════════╝");
    Serial.print("Axis: "); Serial.println(dominantPattern.axis);
    Serial.print("Pattern: "); Serial.println(finalPattern.pattern_type);
    Serial.print("Baseline: "); Serial.println(baseline, 3);
    Serial.print("Amplitude: "); Serial.println(finalPattern.amplitude, 3);
    
    // Show on LCD
    lcdShowBreathResult(dominantPattern.axis, finalPattern.amplitude);
    
    currentState = STATE_MONITORING;
    stateStartTime = millis();
    monitoringStartTime = millis();
    breathCount = 0;
    
    Serial.println("\n╔════════════════════════════════════════════╗");
    Serial.println("║    TAHAP 3: MONITORING (60 detik)          ║");
    Serial.println("╚════════════════════════════════════════════╝\n");
  }
}

// ============= MONITORING =============
void handleMonitoring(sensors_event_t &a, sensors_event_t &temp, float dt) {
  float rawValue = 0;
  if (dominantPattern.axis == 'X') {
    rawValue = a.acceleration.x;
    sensorValue_filtered = kalmanX.getAngle(rawValue, 0, dt);
  } else if (dominantPattern.axis == 'Y') {
    rawValue = a.acceleration.y;
    sensorValue_filtered = kalmanY.getAngle(rawValue, 0, dt);
  } else {
    rawValue = a.acceleration.z - 9.8;
    sensorValue_filtered = kalmanZ.getAngle(rawValue, 0, dt);
  }
  
  movingAvgSum -= movingAvgBuffer[movingAvgIndex];
  movingAvgBuffer[movingAvgIndex] = sensorValue_filtered;
  movingAvgSum += sensorValue_filtered;
  movingAvgIndex = (movingAvgIndex + 1) % MOVING_AVG_SIZE;
  sensorValue = movingAvgSum / MOVING_AVG_SIZE;
  
  String status = "Normal";
  
  if (dominantPattern.pattern_type == "Bidirectional") {
    if (!isPeakDetected && sensorValue > upper_threshold) {
      unsigned long currentTime = millis();
      if (currentTime - lastPeakTime >= MIN_PEAK_INTERVAL) {
        breathCount++;
        isPeakDetected = true;
        lastPeakTime = currentTime;
        status = "INSPIRASI";
      }
    } else if (isPeakDetected && sensorValue < lower_threshold) {
      isPeakDetected = false;
      status = "Ekspirasi";
    }
  } else if (dominantPattern.pattern_type == "Unidirectional+") {
    if (!isPeakDetected && sensorValue > upper_threshold) {
      unsigned long currentTime = millis();
      if (currentTime - lastPeakTime >= MIN_PEAK_INTERVAL) {
        breathCount++;
        isPeakDetected = true;
        lastPeakTime = currentTime;
        status = "PEAK+";
      }
    } else if (isPeakDetected && sensorValue < baseline) {
      isPeakDetected = false;
    }
  } else if (dominantPattern.pattern_type == "Unidirectional-") {
    if (!isPeakDetected && sensorValue < lower_threshold) {
      unsigned long currentTime = millis();
      if (currentTime - lastPeakTime >= MIN_PEAK_INTERVAL) {
        breathCount++;
        isPeakDetected = true;
        lastPeakTime = currentTime;
        status = "PEAK-";
      }
    } else if (isPeakDetected && sensorValue > baseline) {
      isPeakDetected = false;
    }
  }
  
  unsigned long elapsedTime = millis() - monitoringStartTime;
  int seconds = elapsedTime / 1000;
  float currentRR = 0;
  if (elapsedTime > 0) {
    currentRR = (breathCount * 60000.0) / elapsedTime;
  }
  
  // Update LCD
  lcdShowMonitoring(seconds, breathCount, currentRR, status);
  
  // Update Serial (lebih jarang)
  static unsigned long lastPrint = 0;
  if (millis() - lastPrint >= 2000) {
    Serial.print(seconds);
    Serial.print("s | Napas: ");
    Serial.print(breathCount);
    Serial.print(" | RR: ");
    Serial.print(currentRR, 1);
    Serial.print(" bpm | ");
    Serial.println(status);
    lastPrint = millis();
  }
  
  if (elapsedTime >= MONITORING_DURATION) {
    currentState = STATE_RESULT;
  }
}

// ============= RESULT =============
void handleResult() {
  float finalRR = breathCount;
  
  String diagnosis = "";
  if (finalRR >= 30) {
    diagnosis = "TAKIPNEA!";
  } else if (finalRR >= 26) {
    diagnosis = "BORDERLINE";
  } else if (finalRR >= 18) {
    diagnosis = "NORMAL";
  } else {
    diagnosis = "BRADIPNEA!";
  }
  
  // Show on LCD
  lcdShowResult(breathCount, finalRR, diagnosis);
  
  // Print detailed result to Serial
  Serial.println("\n╔════════════════════════════════════════════╗");
  Serial.println("║           HASIL PEMERIKSAAN                ║");
  Serial.println("╚════════════════════════════════════════════╝");
  Serial.println("\nData Pemeriksaan:");
  Serial.print("  ├─ Axis: "); Serial.println(dominantPattern.axis);
  Serial.print("  ├─ Pattern: "); Serial.println(dominantPattern.pattern_type);
  Serial.print("  ├─ Jumlah napas: "); Serial.print(breathCount); Serial.println(" kali");
  Serial.print("  └─ Respiratory Rate: "); Serial.print(finalRR, 0); Serial.println(" napas/menit");
  
  Serial.println("\n╔════════════════════════════════════════════╗");
  Serial.println("║         KLASIFIKASI HASIL                  ║");
  Serial.println("╚════════════════════════════════════════════╝");
  Serial.print("\n>>> STATUS: ");
  Serial.println(diagnosis);
  
  if (finalRR >= 30) {
    Serial.println("\n⚠️  INDIKASI PNEUMONIA - Segera konsultasi dokter!");
  } else if (finalRR >= 26) {
    Serial.println("\n⚡ Monitor ketat");
  } else if (finalRR >= 18) {
    Serial.println("\n✓ Respiratory rate normal");
  } else {
    Serial.println("\n⚠️  RR terlalu rendah - Konsultasi dokter");
  }
  
  Serial.println("\n╔════════════════════════════════════════════╗");
  Serial.println("║        PEMERIKSAAN SELESAI                 ║");
  Serial.println("╚════════════════════════════════════════════╝\n");
  
  while(1) delay(1000);
}