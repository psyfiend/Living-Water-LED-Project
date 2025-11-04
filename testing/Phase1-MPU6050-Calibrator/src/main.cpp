/*
 * MPU-6050 Calibrator
 * Based on the work of Luis Ródenas (luisrodenas IN "ETSETB-UPC.EDU")
 * Adapted for ESP32 and i2cdevlib by J.Rowberg
 * * HOW TO USE:
 * 1. Upload this sketch.
 * 2. Open the Serial Monitor.
 * 3. Place your MPU-6050 on a PERFECTLY FLAT, LEVEL surface.
 * 4. Wait for the "Calibrating... Do not move!" message.
 * 5. After a few seconds, it will print a "Calibration done!" message
 * followed by the exact "mpu.set...Offset()" lines you need.
 * 6. Copy-paste those lines into our main "LivingWater-Phase1-Test" project,
 * replacing the default ones in setup().
*/

#include <Arduino.h>
#include "I2Cdev.h"
#include "MPU6050_6Axis_MotionApps20.h"
#include "Wire.h"

MPU6050 mpu;

// MPU control/status vars
bool dmpReady = false;
uint8_t devStatus;

// --- CALIBRATION ---
const int N_CALIBRATION_READS = 1000; // Number of samples to average
int16_t ax_offset = 0;
int16_t ay_offset = 0;
int16_t az_offset = 0;
int16_t gx_offset = 0;
int16_t gy_offset = 0;
int16_t gz_offset = 0;

void calibrateMPU();

void setup() {
    Serial.begin(115200);
    Wire.begin(PIN_SDA, PIN_SCL);
    Wire.setClock(400000); // 400kHz I2C clock

    mpu.initialize();
    Serial.println(mpu.testConnection() ? F("MPU6050 connection successful") : F("MPU6050 connection failed"));

    // We must initialize the DMP for the calibration to work properly
    Serial.println(F("Initializing DMP..."));
    devStatus = mpu.dmpInitialize();
    if (devStatus == 0) {
        mpu.setDMPEnabled(true);
        Serial.println(F("DMP enabled."));
    } else {
        Serial.print(F("DMP Initialization failed (code "));
        Serial.print(devStatus);
        Serial.println(F(")"));
        return;
    }

    // Give it a second to settle
    delay(1000);

    Serial.println(F("Calibrating... Place sensor on a perfectly flat, level surface and DO NOT MOVE."));

    // Run the calibration
    calibrateMPU();
}

void loop() {
    // Nothing to do in the loop. The work is done in setup().
}

void calibrateMPU() {
    long ax_sum = 0, ay_sum = 0, az_sum = 0;
    long gx_sum = 0, gy_sum = 0, gz_sum = 0;

    // First, read N times to get a stable average
    Serial.println(F("Taking samples..."));
    for (int i = 0; i < N_CALIBRATION_READS; i++) {
        int16_t ax, ay, az, gx, gy, gz;
        mpu.getMotion6(&ax, &ay, &az, &gx, &gy, &gz);
        ax_sum += ax;
        ay_sum += ay;
        az_sum += az;
        gx_sum += gx;
        gy_sum += gy;
        gz_sum += gz;
        delay(2); // Short delay between reads
    }

    // Calculate the averages
    ax_offset = ax_sum / N_CALIBRATION_READS;
    ay_offset = ay_sum / N_CALIBRATION_READS;
    az_offset = az_sum / N_CALIBRATION_READS;
    gx_offset = gx_sum / N_CALIBRATION_READS;
    gy_offset = gy_sum / N_CALIBRATION_READS;
    gz_offset = gz_sum / N_CALIBRATION_READS;

    // The DMP expects the accel offsets to be "gravity-free"
    // The Z-axis should be 1G (16384 in this sensor's scale) when level.
    // So, we subtract that expected 1G from the measured Z-average.
    az_offset -= 16384; 

    // --- We are done! ---
    Serial.println(F("Calibration done!"));
    Serial.println(F("Copy these lines into your main project's setup() function:"));
    Serial.println(F("----------------------------------------------------------"));
    Serial.printf("mpu.setXGyroOffset(%d);\n", gx_offset);
    Serial.printf("mpu.setYGyroOffset(%d);\n", gy_offset);
    Serial.printf("mpu.setZGyroOffset(%d);\n", gz_offset);
    Serial.printf("mpu.setXAccelOffset(%d);\n", ax_offset);
    Serial.printf("mpu.setYAccelOffset(%d);\n", ay_offset);
    Serial.printf("mpu.setZAccelOffset(%d);\n", az_offset);
    Serial.println(F("----------------------------------------------------------"));
}
