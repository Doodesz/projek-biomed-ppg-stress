#include <Wire.h>
#include "MAX30100_PulseOximeter.h"
// #include <StressPredictor.h>   // Use this to use the model from library
#include "../Model/model.h"    // Use this to include the model code directly (bisa diedit untuk debug)

PulseOximeter pox;

// ===== HRV CONFIG =====
const byte RR_SIZE = 15;
float rrList[RR_SIZE];
byte rrCount = 0;

unsigned long lastBeat = 0;
float lastBPM = -1.0;
const float BPM_THRESHOLD = 25.0;
const byte CALIBRATION_BEATS = 5;
float calibrationBpmSum = 0;
byte calibrationBpmCount = 0;
bool isCalibrating = true;
float restingBPM = -1.0;

// Stress Predictor
// StressPredictor stressModel;
Eloquent::ML::Port::StressPredictorRF stressModel;

void onBeatDetected() {
  Serial.println("Beat!");
  
  unsigned long now = millis();
  if (lastBeat == 0) {
    lastBeat = now;
    return;
  }
  
  unsigned long rr = now - lastBeat;
  lastBeat = now;

  float bpm = 60000.0 / rr;

  if (bpm < 35 || bpm > 220) {
    Serial.print("BPM ");
    Serial.print(bpm);
    Serial.println(", tidak masuk akal, diabaikan.");
    return;
  }

  if (isCalibrating) {
    calibrationBpmSum += bpm;
    calibrationBpmCount++;

    Serial.print("Kalibrasi BPM: ");
    Serial.print(calibrationBpmCount);
    Serial.print("/");
    Serial.println(CALIBRATION_BEATS);

    if (calibrationBpmCount < CALIBRATION_BEATS) {
      return;
    }

    restingBPM = calibrationBpmSum / calibrationBpmCount;
    lastBPM = restingBPM;
    isCalibrating = false;

    Serial.print("Resting BPM terkalibrasi: ");
    Serial.println(restingBPM, 1);
    return;
  }

  // Check if BPM is too different from last reading (outlier detection)
  if (lastBPM >= 0 && abs(bpm - lastBPM) > BPM_THRESHOLD) {
    Serial.print("BPM ");
    Serial.print(bpm);
    Serial.println(", melompat terlalu jauh, diabaikan.");
    return;
  }

  if (rrCount < RR_SIZE) {
    rrList[rrCount++] = rr;
  }

  lastBPM = bpm;

  Serial.print("BPM: ");
  Serial.print(bpm);

  if (rrCount >= RR_SIZE) {
    float rmssd = computeRMSSD(rrList, RR_SIZE);

    // Fix #2: hitung mean BPM dari window RR, bukan BPM instan beat terakhir
    float sumRR = 0;
    for (int i = 0; i < RR_SIZE; i++) sumRR += rrList[i];
    float meanBPM = 60000.0 / (sumRR / RR_SIZE);

    Serial.print(" | RMSSD: ");
    Serial.print(rmssd, 2);

    // Prepare normalized feature vector expected by Model/model.h
    float features[2];
    features[0] = (rmssd  - SCALER_MEANS[0]) / SCALER_SCALES[0];
    features[1] = (meanBPM- SCALER_MEANS[1]) / SCALER_SCALES[1];

    int stress = stressModel.predict(features);

    // Fix #5: tampilkan label stres dalam satu baris
    Serial.print(" | STRESS: ");
    Serial.print(stress);
    if      (stress == 0) Serial.println(" (Rendah)");
    else if (stress == 1) Serial.println(" (Sedang)");
    else if (stress == 2) Serial.println(" (Tinggi)");
    else                  Serial.println(" (Unknown)");

    rrCount = 0;
  } else {
    Serial.print(" | Mengumpulkan RR: ");
    Serial.println(rrCount);
  }
}

void setup() {
  Serial.begin(115200);
  while (!Serial)
    ;

  Serial.println("=== HRV + Prediksi Stres ===");
  Serial.println("Inisialisasi sensor MAX30100...");

  // Fix #4: pin I2C eksplisit untuk ESP32 (SDA=21, SCL=22)
  Wire.begin(21, 22);
  Wire.setClock(400000);

  if (!pox.begin()) {
    Serial.println("Sensor tidak ditemukan!");
    while (1)
      ;
  }

  // Set LED drive current to a safer value for some modules
  pox.setIRLedCurrent(MAX30100_LED_CURR_7_6MA);

  // Register a callback for the beat detection
  pox.setOnBeatDetectedCallback(onBeatDetected);

  Serial.println("Sensor siap.");
}

float computeRMSSD(float *rr, int n) {
  if (n < 2)
    return 0;

  float sumSq = 0;
  int count = 0;

  for (int i = 1; i < n; i++) {
    float diff = rr[i] - rr[i - 1];
    sumSq += diff * diff;
    count++;
  }

  return sqrt(sumSq / count);
}

unsigned long lastNoFingerPrint = 0;

void loop() {
  pox.update();

  // Jika tidak ada detak jantung selama lebih dari 2 detik, asumsikan jari dilepas
  if (millis() - lastBeat > 5000) {
    if (millis() - lastNoFingerPrint > 1000) {
      Serial.println("Tempelkan jari...");
      lastNoFingerPrint = millis();
    }
    
    rrCount = 0;
    lastBeat = 0;          // Reset agar RR pertama tidak dihitung dari timestamp lama
    lastBPM = -1.0;
    calibrationBpmSum = 0;
    calibrationBpmCount = 0;
    isCalibrating = true;
    restingBPM = -1.0;
  }
}
