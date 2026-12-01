#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

// Pin Definitions for WeAct ESP32-C3FH4
#define BUTTON_PIN 4
#define LED_PIN    8  // Onboard Blue LED (Active LOW: LOW = ON, HIGH = OFF)

// Custom BLE UUIDs for FocusNode
#define SERVICE_UUID        "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CHAR_NOTIFY_UUID    "beb5483e-36e1-4688-b7f5-ea07361b26a8" // ESP32 -> Phone
#define CHAR_COMMAND_UUID   "6e400002-b5a3-f393-e0a9-e50e24dcca9e" // Phone -> ESP32

BLECharacteristic *pNotifyChar;
volatile bool deviceConnected = false;
bool focusModeActive = false;

// Safe re-advertising flags
volatile bool shouldRestartAdv = false;
unsigned long disconnectTime = 0;

// Non-blocking LED alert variables
volatile bool alertPending = false;
bool alertActive = false;
int blinkTogglesRemaining = 0;
unsigned long lastBlinkTime = 0;
const unsigned long blinkInterval = 120; // ms

// Button debounce variables
int lastButtonState = HIGH;
int stableButtonState = HIGH;
unsigned long lastDebounceTime = 0;
const unsigned long debounceDelay = 50;

// Handle Phone Connection / Disconnection
class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* pServer) {
    deviceConnected = true;
    shouldRestartAdv = false;
    Serial.println("Phone connected to FocusNode!");
  }
  void onDisconnect(BLEServer* pServer) {
    deviceConnected = false;
    shouldRestartAdv = true;
    disconnectTime = millis();
    Serial.println("Phone disconnected. Scheduling re-advertising...");
  }
};

// Handle Commands from Phone (e.g., "CALL" or "SMS")
class CommandCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pCharacteristic) {
    String cmd = String(pCharacteristic->getValue().c_str());
    cmd.trim();
    Serial.print("Command received: ");
    Serial.println(cmd);

    if (cmd == "CALL" || cmd == "SMS") {
      alertPending = true; // Handled non-blockingly in loop()
    }
  }
};

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH); // Start with LED OFF

  // Initialize BLE
  BLEDevice::init("FocusNode");
  BLEServer *pServer = BLEDevice::createServer();
  pServer->setCallbacks(new ServerCallbacks());

  BLEService *pService = pServer->createService(SERVICE_UUID);

  // Characteristic 1: Sends button triggers to phone
  pNotifyChar = pService->createCharacteristic(
                  CHAR_NOTIFY_UUID,
                  BLECharacteristic::PROPERTY_READ |
                  BLECharacteristic::PROPERTY_NOTIFY
                );
  pNotifyChar->addDescriptor(new BLE2902());

  // Characteristic 2: Receives CALL / SMS alerts from phone
  BLECharacteristic *pCmdChar = pService->createCharacteristic(
                                  CHAR_COMMAND_UUID,
                                  BLECharacteristic::PROPERTY_WRITE
                                );
  pCmdChar->setCallbacks(new CommandCallbacks());

  pService->start();

  BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->setScanResponse(true);
  BLEDevice::startAdvertising();

  Serial.println("FocusNode BLE is ready and advertising!");
}

void loop() {
  unsigned long now = millis();

  // 1. Safely restart BLE advertising 300ms after disconnect
  if (shouldRestartAdv && (now - disconnectTime >= 300)) {
    shouldRestartAdv = false;
    BLEDevice::startAdvertising();
    Serial.println("Advertising restarted.");
  }

  // 2. Start LED alert if triggered by phone
  if (alertPending) {
    alertPending = false;
    alertActive = true;
    blinkTogglesRemaining = 12; // 6 full ON/OFF blinks
    lastBlinkTime = now;
    digitalWrite(LED_PIN, LOW); // Start alert with LED ON
  }

  // 3. Handle non-blocking LED blink
  if (alertActive && (now - lastBlinkTime >= blinkInterval)) {
    lastBlinkTime = now;
    blinkTogglesRemaining--;

    if (blinkTogglesRemaining > 0) {
      digitalWrite(LED_PIN, !digitalRead(LED_PIN));
    } else {
      alertActive = false;
      // Restore LED to current focus mode state
      digitalWrite(LED_PIN, focusModeActive ? LOW : HIGH);
    }
  }

  // 4. Button debounce and Focus Mode toggle
  int reading = digitalRead(BUTTON_PIN);

  if (reading != lastButtonState) {
    lastDebounceTime = now;
  }

  if ((now - lastDebounceTime) > debounceDelay) {
    if (reading != stableButtonState) {
      stableButtonState = reading;

      // Trigger when Arcade Button is pressed (LOW)
      if (stableButtonState == LOW) {
        focusModeActive = !focusModeActive;

        // Update LED immediately if an alert isn't currently blinking
        if (!alertActive) {
          digitalWrite(LED_PIN, focusModeActive ? LOW : HIGH);
        }

        String statusMsg = focusModeActive ? "FOCUS_ON" : "FOCUS_OFF";
        Serial.println("Button Pressed -> " + statusMsg);

        if (deviceConnected) {
          pNotifyChar->setValue(statusMsg.c_str());
          pNotifyChar->notify();
        }
      }
    }
  }

  lastButtonState = reading;
}
