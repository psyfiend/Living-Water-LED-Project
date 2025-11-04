#include <Arduino.h>
#include "I2Cdev.h"
#include "MPU6050_6Axis_MotionApps20.h"
#include "Wire.h"

// --- MPU6050 Instance ---
MPU6050 mpu;

// --- MPU control/status vars ---
bool dmpReady = false;  // set true if DMP init was successful
uint8_t mpuIntStatus;   // holds actual interrupt status byte from MPU
uint8_t devStatus;      // return status after each device operation (0 = success, !0 = error)
uint16_t packetSize;    // expected DMP packet size (default is 42 bytes)
uint16_t fifoCount;     // count of all bytes currently in FIFO
uint8_t fifoBuffer[64]; // FIFO storage buffer

// --- Orientation/Motion vars ---
Quaternion q;           // [w, x, y, z]         quaternion container
VectorFloat gravity;    // [x, y, z]            gravity vector
float ypr[3];           // [yaw, pitch, roll]   yaw/pitch/roll container
VectorInt16 aa;         // [x, y, z]            raw accelerometer
VectorInt16 aaReal;     // [x, y, z]            gravity-free accel

// --- ADDED: Low-Pass Filter (EMA) ---
const float ALPHA = 0.95; // Smoothing factor (0.0 = no filter, 1.0 = no change). 0.95 is a good start.
float smoothPitch = 0;
float smoothRoll = 0;

// --- Jolt Detection ---
long lastJoltTime = 0;
const int JOLT_THRESHOLD = 10000; // Raw accel magnitude threshold
const long JOLT_THRESHOLD_SQ = (long)JOLT_THRESHOLD * JOLT_THRESHOLD; // 100,000,000
const int JOLT_COOLDOWN = 500; // ms

// --- Interrupt Handling ---
volatile bool mpuInterrupt = false; // indicates whether MPU interrupt pin has gone high
void IRAM_ATTR dmpDataReady() {
    mpuInterrupt = true;
}

// ================================================================
// ===                      SETUP                               ===
// ================================================================
void setup() {
    // --- Initialize Serial and I2C ---
    Serial.begin(115200);
    Wire.begin(PIN_SDA, PIN_SCL);
    Wire.setClock(400000); // 400kHz I2C clock

    Serial.println(F("Initializing I2C devices..."));
    mpu.initialize();
    pinMode(PIN_INT, INPUT); // Set up the interrupt pin

    // --- Verify connection ---
    Serial.println(F("Testing device connections..."));
    Serial.println(mpu.testConnection() ? F("MPU6050 connection successful") : F("MPU6050 connection failed"));

    // --- <MOVED BLOCK UP> ---
    // We MUST set the offsets BEFORE initializing the DMP
    // Paste your calibration numbers here.
    Serial.println(F("Applying custom sensor offsets..."));
    mpu.setXGyroOffset(-60);
    mpu.setYGyroOffset(12);
    mpu.setZGyroOffset(-2);
    mpu.setXAccelOffset(423);
    mpu.setYAccelOffset(-215);
    mpu.setZAccelOffset(3897);
    // --- </MOVED BLOCK UP> ---

    // --- Load and configure the DMP ---
    Serial.println(F("Initializing DMP..."));
    devStatus = mpu.dmpInitialize();

    // --- <REMOVED BLOCK FROM HERE> ---
    // Serial.println(F("Applying custom sensor offsets..."));
    // ... lines removed ...
    // mpu.setZAccelOffset(YOUR_NEW_Z_ACCEL_OFFSET);
    // --- </REMOVED BLOCK FROM HERE> ---

    // --- Check if the ritual worked ---
    if (devStatus == 0) {
        // --- Turn on the DMP ---
        Serial.println(F("Enabling DMP..."));
        mpu.setDMPEnabled(true);

        // --- Attach the interrupt ---
        Serial.print(F("Attaching interrupt to pin "));
        Serial.println(PIN_INT);
        attachInterrupt(digitalPinToInterrupt(PIN_INT), dmpDataReady, RISING);
        mpuIntStatus = mpu.getIntStatus();

        // Set our flag so the loop() knows it's OK to start
        dmpReady = true;

        // Get expected packet size
        packetSize = mpu.dmpGetFIFOPacketSize();

        // --- ADDED: Prime the filter ---
        // Wait for the first packet to set the initial "level"
        Serial.println(F("Waiting for first DMP packet to prime filter..."));
        while (!mpuInterrupt && fifoCount < packetSize) {
            // wait
        }
        // Manually run the first read to get a baseline
        mpuInterrupt = false;
        mpuIntStatus = mpu.getIntStatus();
        fifoCount = mpu.getFIFOCount();
        if ((mpuIntStatus & _BV(MPU6050_INTERRUPT_DMP_INT_BIT))) {
            while (fifoCount < packetSize) fifoCount = mpu.getFIFOCount();
            mpu.getFIFOBytes(fifoBuffer, packetSize);
            fifoCount -= packetSize;
            mpu.dmpGetQuaternion(&q, fifoBuffer);
            mpu.dmpGetGravity(&gravity, &q);
            mpu.dmpGetYawPitchRoll(ypr, &q, &gravity);
            // Set the initial smoothed values
            smoothPitch = ypr[1] * 180/M_PI;
            smoothRoll = ypr[2] * 180/M_PI;
            Serial.println(F("Filter primed. Starting loop."));
        }
        // --- END ADDED SECTION ---

    } else {
        // ERROR!
        // 1 = initial memory load failed
        // 2 = DMP configuration updates failed
        Serial.print(F("DMP Initialization failed (code "));
        Serial.print(devStatus);
        Serial.println(F(")"));
    }
}

// ================================================================
// ===                       LOOP                               ===
// ================================================================
void loop() {
    // If DMP is not ready, don't do anything
    if (!dmpReady) return;

    // Wait for MPU interrupt or extra packets
    if (!mpuInterrupt && fifoCount < packetSize) {
        // no data, so just return
        return;
    }

    // We have data! Reset the interrupt flag
    mpuInterrupt = false;
    mpuIntStatus = mpu.getIntStatus();

    // Get FIFO count
    fifoCount = mpu.getFIFOCount();

    // Check for overflow
    if ((mpuIntStatus & _BV(MPU6050_INTERRUPT_FIFO_OFLOW_BIT)) || fifoCount >= 1024) {
        // reset so we can continue
        mpu.resetFIFO();
        Serial.println(F("FIFO overflow!"));

    // Check for DMP data ready interrupt
    } else if (mpuIntStatus & _BV(MPU6050_INTERRUPT_DMP_INT_BIT)) {
        
        // Read packets from FIFO
        while (fifoCount < packetSize) fifoCount = mpu.getFIFOCount();

        // Read one packet from FIFO
        mpu.getFIFOBytes(fifoBuffer, packetSize);
        
        // track FIFO count here in case there is > 1 packet available
        fifoCount -= packetSize;

        // --- THIS IS THE PAYLOAD ---
        // Get the stable Pitch and Roll from the DMP's fused Quaternion data
        mpu.dmpGetQuaternion(&q, fifoBuffer);
        mpu.dmpGetGravity(&gravity, &q);
        mpu.dmpGetYawPitchRoll(ypr, &q, &gravity);

        // --- UPDATED: Apply the filter ---
        float pitch = ypr[1] * 180/M_PI;
        float roll = ypr[2] * 180/M_PI;

        smoothPitch = (ALPHA * smoothPitch) + ((1 - ALPHA) * pitch);
        smoothRoll = (ALPHA * smoothRoll) + ((1 - ALPHA) * roll);
        // --- END UPDATED SECTION ---


        // --- SUCCESS! Print Pitch and Roll ---
        // --- UPDATED: Print the SMOOTH values ---
        Serial.printf("PITCH: %6.2f | ROLL: %6.2f | ", smoothPitch, smoothRoll);

        // --- Phase 1 Jolt Detection ---
        // Get the "real" acceleration (world-frame, gravity-free)
        mpu.dmpGetAccel(&aa, fifoBuffer); // Get raw accel
        mpu.dmpGetLinearAccel(&aaReal, &aa, &gravity); // Process it to remove gravity
        
        // Calculate squared magnitude to avoid sqrt()
        // Cast to long to prevent overflow during multiplication
        long magSq = (long)aaReal.x * aaReal.x + (long)aaReal.y * aaReal.y + (long)aaReal.z * aaReal.z;

        // Check against our squared threshold and cooldown
        if (magSq > JOLT_THRESHOLD_SQ && (millis() - lastJoltTime > JOLT_COOLDOWN)) {
            Serial.print(F("JOLT! (mag^2: "));
            Serial.print(magSq);
            Serial.println(F(")"));
            lastJoltTime = millis();
        } else {
            Serial.println(); // Just a newline to finish the line
        }
    }
}

