#include <Arduino.h>
#include <WiFi.h>
#include <Wire.h>
#include <HTTPClient.h>
#include <SensirionI2cScd4x.h>

// ==========================================
// CONFIGURATION
// ==========================================
//const char* WIFI_SSID     = "IUB-Wave-7";
//const char* WIFI_SSID     = "CENLAB_IoT";
//const char* WIFI_PASSWORD = "cen12345678";
//const char* WIFI_SSID     = "ZINAT ZAMAN";
//const char* WIFI_PASSWORD = "111222333";
//const char* WIFI_SSID     = "Asaduzzaman_2.4G";
//const char* WIFI_PASSWORD = "01951664963";
const char* WIFI_SSID     = "FAB_Lab_IUB_2.4G";
const char* WIFI_PASSWORD = "fabbersxiub";

const char* FIREBASE_HOST = "https://soil-co2-monitor-default-rtdb.firebaseio.com";

// Sensor Measurement Interval in milliseconds
const unsigned long MEASUREMENT_INTERVAL = 5000;
unsigned long lastMeasurementTime = 0;

// Make sure NO_ERROR is defined the way this library expects
#ifdef NO_ERROR
#undef NO_ERROR
#endif
#define NO_ERROR 0

// Object Instantiation
SensirionI2cScd4x scd4x;

static char errorMessage[64];
static int16_t error;

// Function Declarations
void connectToWiFi();
void printSerialNumber(uint64_t serialNumber);
void sendToFirebase(uint16_t co2, float temperature, float humidity);

void sendToFirebase(uint16_t co2, float temperature, float humidity) {
    if (WiFi.status() != WL_CONNECTED) return;

    HTTPClient http;
    String url = String(FIREBASE_HOST) + "/readings.json";

    http.begin(url);
    http.addHeader("Content-Type", "application/json");

    String payload = "{";
    payload += "\"co2\":" + String(co2) + ",";
    payload += "\"temperature\":" + String(temperature, 2) + ",";
    payload += "\"humidity\":" + String(humidity, 2) + ",";
    payload += "\"timestamp\":" + String(millis());
    payload += "}";

    int httpResponseCode = http.POST(payload);

    if (httpResponseCode > 0) {
        Serial.print(F("Firebase upload OK, code: "));
        Serial.println(httpResponseCode);
    } else {
        Serial.print(F("Firebase upload failed, error: "));
        Serial.println(http.errorToString(httpResponseCode));
    }

    http.end();
}

void setup() {
    Serial.begin(115200);
    // Wait for Serial Monitor to open (timeout after 5 seconds)
    unsigned long startSerial = millis();
    while (!Serial && (millis() - startSerial < 5000));

    Serial.println();
    Serial.println(F("========================================"));
    Serial.println(F("  CO2 Soil Efflux Monitoring Node      "));
    Serial.println(F("========================================"));

    // 1. Initialize Wi-Fi
    connectToWiFi();

    // 2. Initialize I2C Communication
    // ESP32-C6 pins: SDA = GPIO 6, SCL = GPIO 7
    Wire.begin(6, 7);

    // 3. Initialize SCD40/SCD41 Sensor
    // SCD41_I2C_ADDR_62 also works fine for the SCD40 (same default address 0x62)
    scd4x.begin(Wire, SCD41_I2C_ADDR_62);

    delay(30); // Let sensor settle into a clean state

    // Wake up the sensor in case it was in a low-power/sleep state
    error = scd4x.wakeUp();
    if (error != NO_ERROR) {
        Serial.print(F("Error trying to execute wakeUp(): "));
        errorToString(error, errorMessage, sizeof errorMessage);
        Serial.println(errorMessage);
    }

    // Stop any previously running periodic measurement
    error = scd4x.stopPeriodicMeasurement();
    if (error != NO_ERROR) {
        Serial.print(F("Error stopping measurement: "));
        errorToString(error, errorMessage, sizeof errorMessage);
        Serial.println(errorMessage);
    }

    // Reinitialize sensor to a known/clean state
    error = scd4x.reinit();
    if (error != NO_ERROR) {
        Serial.print(F("Error trying to execute reinit(): "));
        errorToString(error, errorMessage, sizeof errorMessage);
        Serial.println(errorMessage);
    }

    // Retrieve Serial Number to verify I2C communication
    uint64_t serialNumber = 0;
    error = scd4x.getSerialNumber(serialNumber);
    if (error != NO_ERROR) {
        Serial.print(F("Error getting serial number: "));
        errorToString(error, errorMessage, sizeof errorMessage);
        Serial.println(errorMessage);
        Serial.println(F("Check your I2C wiring (SDA/SCL) and power supply!"));
    } else {
        Serial.print(F("SCD40 Sensor Serial Number: "));
        printSerialNumber(serialNumber);
        Serial.println();
    }

    // Start periodic measurements (SCD40/41 outputs data every 5 seconds)
    error = scd4x.startPeriodicMeasurement();
    if (error != NO_ERROR) {
        Serial.print(F("Error starting periodic measurement: "));
        errorToString(error, errorMessage, sizeof errorMessage);
        Serial.println(errorMessage);
    } else {
        Serial.println(F("SCD40 measurement started successfully. Warming up sensor..."));
    }

    Serial.println(F("----------------------------------------"));
}

void loop() {
    // Keep Wi-Fi connected automatically
    if (WiFi.status() != WL_CONNECTED) {
        connectToWiFi();
    }

    // Poll for new sensor data
    if (millis() - lastMeasurementTime >= MEASUREMENT_INTERVAL) {
        lastMeasurementTime = millis();

        bool dataReady = false;

        // Check if data is ready to read
        error = scd4x.getDataReadyStatus(dataReady);
        if (error != NO_ERROR) {
            Serial.print(F("Error checking data ready status: "));
            errorToString(error, errorMessage, sizeof errorMessage);
            Serial.println(errorMessage);
            return;
        }

        if (dataReady) {
            uint16_t co2 = 0;
            float temperature = 0.0f;
            float humidity = 0.0f;

            // Read measurement values from SCD40/41
            error = scd4x.readMeasurement(co2, temperature, humidity);
            if (error != NO_ERROR) {
                Serial.print(F("Error reading measurement: "));
                errorToString(error, errorMessage, sizeof errorMessage);
                Serial.println(errorMessage);
            } else if (co2 == 0) {
                Serial.println(F("Invalid CO2 reading (0 ppm). Waiting for next cycle."));
            } else {
                // Output telemetry to Serial Stream
                Serial.print(F("[DATA] CO2: "));
                Serial.print(co2);
                Serial.print(F(" ppm | Temp: "));
                Serial.print(temperature, 2);
                Serial.print(F(" C | Humidity: "));
                Serial.print(humidity, 2);
                Serial.print(F(" % | Wi-Fi RSSI: "));
                Serial.print(WiFi.RSSI());
                Serial.println(F(" dBm"));

                // Send this reading to the Firebase cloud database
                sendToFirebase(co2, temperature, humidity);
            }
        }
    }
}

// Helper: Connect to Wi-Fi Network
void connectToWiFi() {
    if (WiFi.status() == WL_CONNECTED) return;

    Serial.print(F("Connecting to Wi-Fi SSID: "));
    Serial.println(WIFI_SSID);

    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    uint8_t retries = 0;
    while (WiFi.status() != WL_CONNECTED && retries < 20) {
        delay(500);
        Serial.print(F("."));
        retries++;
    }

    if (WiFi.status() == WL_CONNECTED) {
        Serial.println();
        Serial.print(F("Wi-Fi Connected! IP Address: "));
        Serial.println(WiFi.localIP());
    } else {
        Serial.println();
        Serial.println(F("Wi-Fi Connection Failed. Will retry during next loop."));
    }
}

// Helper: Print the 64-bit serial number as hex
void printSerialNumber(uint64_t serialNumber) {
    Serial.print(F("0x"));
    Serial.print((uint32_t)(serialNumber >> 32), HEX);
    Serial.print((uint32_t)(serialNumber & 0xFFFFFFFF), HEX);
}
