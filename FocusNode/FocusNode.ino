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
int connectedCount = 0;

// Button debounce variables
int lastButtonState = HIGH;
unsigned long lastDebounceTime = 0;
const unsigned long debounceDelay = 50;

// Handle Multiple Phone Connections / Disconnections
class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* pServer) {
    connectedCount++;
    digitalWrite(LED_PIN, LOW); // LED ON while at least 1 phone is connected
    Serial.print("Phone connected! Total connected: ");
    Serial.println(connectedCount);
    // Keep advertising so up to 3 phones can connect at any time gap
    BLEDevice::startAdvertising();
  }
  void onDisconnect(BLEServer* pServer) {
    if (connectedCount > 0) connectedCount--;
    if (connectedCount == 0) {
      digitalWrite(LED_PIN, HIGH); // LED OFF when no phones are connected
    }
    Serial.print("Phone disconnected. Total connected: ");
    Serial.println(connectedCount);
    BLEDevice::startAdvertising();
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
      // Rapid blink alert on the LED
      for (int i = 0; i < 6; i++) {
        digitalWrite(LED_PIN, LOW);
        delay(120);
        digitalWrite(LED_PIN, HIGH);
        delay(120);
      }
      // Restore LED state
      digitalWrite(LED_PIN, connectedCount > 0 ? LOW : HIGH);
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

  // Characteristic 1: Sends FOCUS_OFF trigger to all connected phones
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

  Serial.println("FocusNode BLE ready. Waiting for phones...");
}

void loop() {
  int reading = digitalRead(BUTTON_PIN);

  if (reading != lastButtonState) {
    lastDebounceTime = millis();
  }

  if ((millis() - lastDebounceTime) > debounceDelay) {
    static int stableState = HIGH;
    if (reading != stableState) {
      stableState = reading;

      // Arcade Button pressed -> Unlock MacroDroid & Disconnect all phones
      if (stableState == LOW && connectedCount > 0) {
        Serial.println("Button Pressed -> Sending FOCUS_OFF and disconnecting...");
        
        pNotifyChar->setValue("FOCUS_OFF");
        pNotifyChar->notify();      // Tells MacroDroid to set Focus_Locked = False
        
        digitalWrite(LED_PIN, HIGH); // Turn LED OFF
        delay(300);                  // Give phones time to receive FOCUS_OFF
        ESP.restart();               // Cleanly drop all BLE connections and re-advertise
      }
    }
  }

  lastButtonState = reading;
}


