#include <SPI.h>
#include <MFRC522.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <ESP32WebServer.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <EEPROM.h>
#include <time.h>

// --- OLED DISPLAY CONFIGURATION ---
#define SCREEN_WIDTH   128
#define SCREEN_HEIGHT  64     // Change to 32 if using a 0.91" 128x32 OLED
#define OLED_RESET     -1
#define OLED_ADDR      0x3C   // Common I2C address (try 0x3D if blank)
#define I2C_SDA_PIN    21
#define I2C_SCL_PIN    22

// --- PIN DEFINITIONS ---
#define SS_PIN         2
#define RST_PIN        15
#define ADD_REMOVE_PIN 4
#define BUZZER_PIN     14

// WiFi Status LED Pins
#define GREEN_LED_PIN  13
#define RED_LED_PIN    12

// Ultrasonic Sensor Pins (HC-SR04)
#define TRIG_PIN       16
#define ECHO_PIN       17

// Motor Driver Pins (L298N)
#define MOTOR_IN1      27
#define MOTOR_IN2      26
#define MOTOR_IN3      25
#define MOTOR_IN4      33

// Ultrasonic Distance Thresholds (in cm)
#define MIN_SAFE_DIST        12   // Auto mode: below 12 cm -> Move backward slightly
#define STOP_DIST            20   // Auto mode: 12 cm to 20 cm -> Stop (target reached)
#define MAX_FOLLOW_DIST      65   // Auto mode: 21 cm to 65 cm -> Move forward (follow human)
#define MANUAL_OBSTACLE_DIST 20   // Manual mode: block forward movement if obstacle <= 20 cm

// --- EEPROM CONFIGURATION ---
#define MAX_PRODUCTS   20
#define EEPROM_SIZE    2048
#define EEPROM_MAGIC   0x53435254 // Signature ("SCRT") to validate saved EEPROM data

// --- WIFI CREDENTIALS ---
const char* ssid = "Prateek";
const char* password = "justdoelectronics@#12345";

ESP32WebServer server(80);
MFRC522 mfrc522(SS_PIN, RST_PIN);
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// --- SYSTEM STATE VARIABLES ---
double totalBill = 0.0;
int totalItems = 0;
String currentRobotState = "STOPPED";
String lastScannedTag = "NONE";

bool oledReady = false;
bool autoFollowMode = false;      // false = MANUAL MODE, true = ULTRASONIC FOLLOW MODE
bool manualForwardActive = false; // Tracks if manual Forward button is actively driving
bool wasWifiConnected = false;

int currentDistanceCm = 999;
int motorSpeed = 200;

unsigned long buzzerOffTime = 0;
bool buzzerActive = false;
unsigned long oledRevertTime = 0;
bool oledNeedsRevert = false;
unsigned long lastRfidCheck = 0;
unsigned long lastUltrasonicCheck = 0;
unsigned long lastWifiCheck = 0;

struct Product {
  String tagID;
  String name;
  double price;
  int stock;
  int quantity;
};

// Fixed-size struct for safe ESP32 EEPROM read/write
struct StoredProduct {
  char tagID[20];
  char name[32];
  double price;
  int32_t stock;
};

// No predefined products - loaded dynamically from EEPROM
Product products[MAX_PRODUCTS];
int numProducts = 0;

const char* ntpServer = "pool.ntp.org";
const long gmtOffset_sec = 19800;
const int daylightOffset_sec = 0;

// --- FUNCTION PROTOTYPES ---
void setupWifi();
void updateWifiStatusLeds();
void setupOled();
void drawOledHeader();
void setupWebServer();
void setupPins();
void loadProductsFromEEPROM();
void saveProductsToEEPROM();
void eraseAllProductsFromEEPROM();

void handleRootPage();
void handleCartDataJson();
void handleRfidTag();
void handleItemChange();
void handleAddOrUpdateProduct();
void handleDeleteProduct();
void handleEraseEeprom();
void handleClearCart();
void updateOledDisplay(const String& line1, const String& line2);
void updateOledIdleState();
void triggerBuzzer(unsigned long durationMs = 250);
void scheduleOledRevert(unsigned long delayMs = 1500);
void handleNonBlockingTimers();
void handleCsvDownload();
String getFormattedDateTime();

void handleMotorControl();
void handleModeChange();
void handleSpeedChange();
int readUltrasonicDistance();
bool isObstacleAhead(int distCm);
void updateUltrasonicFollow();
void moveForward();
void moveBackward();
void turnLeft();
void turnRight();
void stopMotors();

void setup() {
  Serial.begin(115200);

  // Explicit SPI pins so GPIO 5 remains completely free for GREEN_LED_PIN
  SPI.begin(18, 19, 23, SS_PIN);
  mfrc522.PCD_Init();

  setupPins();
  stopMotors();

  // Initialize EEPROM and load saved RFID products
  EEPROM.begin(EEPROM_SIZE);
  loadProductsFromEEPROM();

  setupOled();
  setupWifi();
  setupWebServer();

  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
  server.begin();
}

void loop() {
  server.handleClient();
  handleNonBlockingTimers();

  unsigned long now = millis();

  // Monitor WiFi status & update Green/Red LEDs every 500ms
  if (now - lastWifiCheck >= 500) {
    lastWifiCheck = now;
    updateWifiStatusLeds();
  }

  // Check RFID every 80ms
  if (now - lastRfidCheck >= 80) {
    lastRfidCheck = now;
    handleRfidTag();
  }

  // Read Ultrasonic & run Auto-Follow or Manual Obstacle Safety every 100ms
  if (now - lastUltrasonicCheck >= 100) {
    lastUltrasonicCheck = now;
    currentDistanceCm = readUltrasonicDistance();

    if (autoFollowMode) {
      updateUltrasonicFollow();
    } else if (manualForwardActive && isObstacleAhead(currentDistanceCm)) {
      // Stop immediately if an obstacle appears while driving forward manually
      manualForwardActive = false;
      stopMotors();
      currentRobotState = "OBSTACLE BLOCKED";
      updateOledDisplay("OBSTACLE AHEAD!", "Dist: " + String(currentDistanceCm) + " cm");
      triggerBuzzer(300);
      scheduleOledRevert(1200);
    }
  }
}

void setupPins() {
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  pinMode(ADD_REMOVE_PIN, INPUT_PULLUP);

  // WiFi LEDs: Start with Red ON (disconnected), Green OFF
  pinMode(GREEN_LED_PIN, OUTPUT);
  pinMode(RED_LED_PIN, OUTPUT);
  digitalWrite(GREEN_LED_PIN, LOW);
  digitalWrite(RED_LED_PIN, HIGH);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  digitalWrite(TRIG_PIN, LOW);

  pinMode(MOTOR_IN1, OUTPUT);
  pinMode(MOTOR_IN2, OUTPUT);
  pinMode(MOTOR_IN3, OUTPUT);
  pinMode(MOTOR_IN4, OUTPUT);
}

// --- OLED DISPLAY FUNCTIONS ---
void setupOled() {
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println("SSD1306 OLED not found! Check wiring or I2C address (0x3C/0x3D).");
    oledReady = false;
    return;
  }

  oledReady = true;
  display.setTextColor(SSD1306_WHITE);
  display.setTextWrap(true);
  updateOledDisplay("WELCOME TO", "SMART CART BOT");
  delay(1500);
  updateOledIdleState();
}

void drawOledHeader() {
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(autoFollowMode ? "MODE:AUTO" : "MODE:MAN");

  String wifiTxt = (WiFi.status() == WL_CONNECTED) ? "WiFi:ON" : "WiFi:OFF";
  int xPos = SCREEN_WIDTH - (wifiTxt.length() * 6);
  display.setCursor(xPos, 0);
  display.print(wifiTxt);

  display.drawLine(0, 10, SCREEN_WIDTH - 1, 10, SSD1306_WHITE);
}

void updateOledDisplay(const String& line1, const String& line2) {
  if (!oledReady) return;

  display.clearDisplay();

#if SCREEN_HEIGHT >= 64
  drawOledHeader();

  // Line 1 (header / action)
  display.setTextSize(line1.length() <= 10 ? 2 : 1);
  display.setCursor(0, 16);
  display.println(line1);

  // Line 2 (details / value)
  if (line2.length() > 0) {
    display.setTextSize(line2.length() <= 10 ? 2 : 1);
    display.setCursor(0, 38);
    display.println(line2);
  }
#else
  // Compact 128x32 layout
  display.setTextSize(1);
  display.setCursor(0, 2);
  display.println(line1);
  display.setCursor(0, 18);
  display.println(line2);
#endif

  display.display();
}

void updateOledIdleState() {
  if (!oledReady) return;

  display.clearDisplay();

#if SCREEN_HEIGHT >= 64
  drawOledHeader();

  if (totalItems == 0) {
    display.setTextSize(2);
    display.setCursor(8, 18);
    display.print("SCAN ITEM");

    display.setTextSize(1);
    display.setCursor(16, 40);
    display.print("Add item to cart");
  } else {
    display.setTextSize(1);
    display.setCursor(0, 16);
    display.print("Items in Cart: ");
    display.print(totalItems);

    String billStr = "Rs " + String(totalBill, 2);
    display.setTextSize(billStr.length() <= 10 ? 2 : 1);
    display.setCursor(0, 30);
    display.print(billStr);
  }

  // Bottom IP / Status Bar
  display.setTextSize(1);
  display.setCursor(0, 55);
  if (WiFi.status() == WL_CONNECTED) {
    display.print("IP: ");
    display.print(WiFi.localIP().toString());
  } else {
    display.print("Offline | Scan RFID");
  }
#else
  // Compact 128x32 layout
  display.setTextSize(1);
  if (totalItems == 0) {
    display.setCursor(0, 2);
    display.print("PLZ ADD ITEM TO CART");
    display.setCursor(0, 18);
    display.print(WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : "WiFi Offline");
  } else {
    display.setCursor(0, 2);
    display.print("Items: " + String(totalItems));
    display.setCursor(0, 18);
    display.print("Total: Rs " + String(totalBill, 2));
  }
#endif

  display.display();
}

// --- EEPROM STORAGE FUNCTIONS ---
void loadProductsFromEEPROM() {
  uint32_t magic = 0;
  int32_t count = 0;
  EEPROM.get(0, magic);
  EEPROM.get(sizeof(uint32_t), count);

  if (magic == EEPROM_MAGIC && count >= 0 && count <= MAX_PRODUCTS) {
    numProducts = count;
    int addr = sizeof(uint32_t) + sizeof(int32_t);
    for (int i = 0; i < numProducts; i++) {
      StoredProduct sp;
      EEPROM.get(addr, sp);
      sp.tagID[sizeof(sp.tagID) - 1] = '\0';
      sp.name[sizeof(sp.name) - 1] = '\0';

      products[i].tagID = String(sp.tagID);
      products[i].name = String(sp.name);
      products[i].price = sp.price;
      products[i].stock = sp.stock;
      products[i].quantity = 0;
      addr += sizeof(StoredProduct);
    }
    Serial.printf("Loaded %d RFID products from EEPROM.\n", numProducts);
  } else {
    numProducts = 0;
    Serial.println("EEPROM empty or uninitialized. Starting with 0 products.");
  }
}

void saveProductsToEEPROM() {
  uint32_t magic = EEPROM_MAGIC;
  int32_t count = numProducts;
  EEPROM.put(0, magic);
  EEPROM.put(sizeof(uint32_t), count);

  int addr = sizeof(uint32_t) + sizeof(int32_t);
  for (int i = 0; i < numProducts; i++) {
    StoredProduct sp;
    memset(&sp, 0, sizeof(StoredProduct));
    strncpy(sp.tagID, products[i].tagID.c_str(), sizeof(sp.tagID) - 1);
    strncpy(sp.name, products[i].name.c_str(), sizeof(sp.name) - 1);
    sp.price = products[i].price;
    // Save full available store stock (remaining + items currently in cart)
    sp.stock = products[i].stock + products[i].quantity;
    EEPROM.put(addr, sp);
    addr += sizeof(StoredProduct);
  }
  EEPROM.commit();
  Serial.printf("Saved %d RFID products to EEPROM.\n", numProducts);
}

void eraseAllProductsFromEEPROM() {
  numProducts = 0;
  totalBill = 0.0;
  totalItems = 0;

  for (int i = 0; i < EEPROM_SIZE; i++) {
    EEPROM.write(i, 0xFF);
  }
  EEPROM.commit();
  Serial.println("EEPROM completely erased.");
}

// --- WIFI & LED STATUS ---
void updateWifiStatusLeds() {
  bool connected = (WiFi.status() == WL_CONNECTED);

  if (connected) {
    digitalWrite(GREEN_LED_PIN, HIGH);
    digitalWrite(RED_LED_PIN, LOW);
    if (!wasWifiConnected) {
      wasWifiConnected = true;
      Serial.print("WiFi Connected! IP: ");
      Serial.println(WiFi.localIP());
      updateOledDisplay("WiFi Connected:", WiFi.localIP().toString());
      scheduleOledRevert(2500);
    }
  } else {
    digitalWrite(GREEN_LED_PIN, LOW);
    digitalWrite(RED_LED_PIN, HIGH);
    if (wasWifiConnected) {
      wasWifiConnected = false;
      Serial.println("WiFi Disconnected! Reconnecting...");
      updateOledDisplay("WiFi Lost!", "Reconnecting...");
      scheduleOledRevert(2000);
    }
  }
}

void setupWifi() {
  digitalWrite(GREEN_LED_PIN, LOW);
  digitalWrite(RED_LED_PIN, HIGH);

  updateOledDisplay("Connecting to", "WiFi...");
  Serial.print("Connecting to WiFi");

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);
  WiFi.begin(ssid, password);

  // Wait up to 15 seconds so RFID & obstacle avoidance still work if WiFi is off
  unsigned long startAttempt = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startAttempt < 15000) {
    delay(400);
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {
    wasWifiConnected = true;
    digitalWrite(GREEN_LED_PIN, HIGH);
    digitalWrite(RED_LED_PIN, LOW);
    Serial.println("\n=================================");
    Serial.print("Connected! Open Browser at IP: ");
    Serial.println(WiFi.localIP());
    Serial.println("=================================");
    updateOledDisplay("IP Address:", WiFi.localIP().toString());
    delay(2500);
  } else {
    wasWifiConnected = false;
    digitalWrite(GREEN_LED_PIN, LOW);
    digitalWrite(RED_LED_PIN, HIGH);
    Serial.println("\nWiFi not connected yet. Running in offline mode (Red LED ON).");
    updateOledDisplay("WiFi Not Found", "Offline Mode");
    delay(2000);
  }
  updateOledIdleState();
}

// --- ULTRASONIC SENSOR & OBSTACLE / FOLLOW LOGIC ---
int readUltrasonicDistance() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  // 25ms timeout (~4.2m max) keeps loop non-blocking for WebServer & RFID
  long duration = pulseIn(ECHO_PIN, HIGH, 25000);
  if (duration == 0) {
    return 999; // Out of range / no echo
  }
  int distance = (int)(duration * 0.0343 / 2.0);
  return distance;
}

bool isObstacleAhead(int distCm) {
  return (distCm > 2 && distCm <= MANUAL_OBSTACLE_DIST);
}

void updateUltrasonicFollow() {
  if (currentDistanceCm > 2 && currentDistanceCm < MIN_SAFE_DIST) {
    moveBackward();
    currentRobotState = "TOO CLOSE (BACKING UP)";
  }
  else if (currentDistanceCm >= MIN_SAFE_DIST && currentDistanceCm <= STOP_DIST) {
    stopMotors();
    currentRobotState = "HOLDING POSITION";
  }
  else if (currentDistanceCm > STOP_DIST && currentDistanceCm <= MAX_FOLLOW_DIST) {
    moveForward();
    currentRobotState = "FOLLOWING HUMAN";
  }
  else {
    stopMotors();
    currentRobotState = "WAITING FOR HUMAN";
  }
}

// --- MOTOR FUNCTIONS ---
void moveForward() {
  analogWrite(MOTOR_IN1, motorSpeed);
  analogWrite(MOTOR_IN2, 0);
  analogWrite(MOTOR_IN3, motorSpeed);
  analogWrite(MOTOR_IN4, 0);
  currentRobotState = "MOVING FORWARD";
}

void moveBackward() {
  analogWrite(MOTOR_IN1, 0);
  analogWrite(MOTOR_IN2, motorSpeed);
  analogWrite(MOTOR_IN3, 0);
  analogWrite(MOTOR_IN4, motorSpeed);
  currentRobotState = "MOVING BACKWARD";
}

void turnLeft() {
  int turnSpeed = min(255, motorSpeed + 20);
  analogWrite(MOTOR_IN1, 0);
  analogWrite(MOTOR_IN2, turnSpeed);
  analogWrite(MOTOR_IN3, turnSpeed);
  analogWrite(MOTOR_IN4, 0);
  currentRobotState = "TURNING LEFT";
}

void turnRight() {
  int turnSpeed = min(255, motorSpeed + 20);
  analogWrite(MOTOR_IN1, turnSpeed);
  analogWrite(MOTOR_IN2, 0);
  analogWrite(MOTOR_IN3, 0);
  analogWrite(MOTOR_IN4, turnSpeed);
  currentRobotState = "TURNING RIGHT";
}

void stopMotors() {
  analogWrite(MOTOR_IN1, 0);
  analogWrite(MOTOR_IN2, 0);
  analogWrite(MOTOR_IN3, 0);
  analogWrite(MOTOR_IN4, 0);
  currentRobotState = "STOPPED";
}

// --- WEB HANDLERS FOR ROBOT & MODE ---
void handleModeChange() {
  if (server.hasArg("set")) {
    String m = server.arg("set");
    manualForwardActive = false;
    if (m == "AUTO") {
      autoFollowMode = true;
      currentRobotState = "AUTO FOLLOW READY";
      updateOledDisplay("Mode Switched:", "HUMAN FOLLOW");
    } else {
      autoFollowMode = false;
      stopMotors();
      updateOledDisplay("Mode Switched:", "MANUAL CTRL");
    }
    triggerBuzzer(150);
    scheduleOledRevert(1500);
  }
  server.send(200, "text/plain", autoFollowMode ? "AUTO" : "MANUAL");
}

void handleMotorControl() {
  // Ignore manual buttons if Ultrasonic Auto-Follow is active
  if (autoFollowMode) {
    server.send(200, "text/plain", currentRobotState);
    return;
  }

  if (server.hasArg("dir")) {
    String dir = server.arg("dir");
    if (dir == "F") {
      // Take fresh ultrasonic reading before allowing forward movement
      currentDistanceCm = readUltrasonicDistance();
      if (isObstacleAhead(currentDistanceCm)) {
        manualForwardActive = false;
        stopMotors();
        currentRobotState = "OBSTACLE BLOCKED";
        updateOledDisplay("OBSTACLE AHEAD!", "Dist: " + String(currentDistanceCm) + " cm");
        triggerBuzzer(300);
        scheduleOledRevert(1200);
      } else {
        manualForwardActive = true;
        moveForward();
      }
    } else {
      manualForwardActive = false;
      if (dir == "B") moveBackward();
      else if (dir == "L") turnLeft();
      else if (dir == "R") turnRight();
      else stopMotors();
    }
  }
  server.send(200, "text/plain", currentRobotState);
}

void handleSpeedChange() {
  if (server.hasArg("val")) {
    motorSpeed = constrain(server.arg("val").toInt(), 70, 255);
  }
  server.send(200, "text/plain", String(motorSpeed));
}

void setupWebServer() {
  server.on("/", handleRootPage);
  server.on("/cart-data", handleCartDataJson);
  server.on("/mode", handleModeChange);
  server.on("/move", handleMotorControl);
  server.on("/speed", handleSpeedChange);
  server.on("/item", handleItemChange);
  server.on("/add-product", handleAddOrUpdateProduct);
  server.on("/delete-product", handleDeleteProduct);
  server.on("/erase-eeprom", handleEraseEeprom);
  server.on("/clear-cart", handleClearCart);
  server.on("/download-csv", handleCsvDownload);
}

String getFormattedDateTime() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo, 5)) {
    return "Local Mode";
  }
  char timeStringBuff[40];
  strftime(timeStringBuff, sizeof(timeStringBuff), "%d %b %Y | %H:%M:%S", &timeinfo);
  return String(timeStringBuff);
}

void handleCartDataJson() {
  String json;
  json.reserve(2500);
  json = "{";
  json += "\"time\":\"" + getFormattedDateTime() + "\",";
  json += "\"totalItems\":" + String(totalItems) + ",";
  json += "\"totalBill\":\"" + String(totalBill, 2) + "\",";
  json += "\"mode\":\"" + String(autoFollowMode ? "AUTO" : "MANUAL") + "\",";
  json += "\"distance\":" + String(currentDistanceCm) + ",";
  json += "\"robotState\":\"" + currentRobotState + "\",";
  json += "\"speed\":" + String(motorSpeed) + ",";
  json += "\"lastTag\":\"" + lastScannedTag + "\",";
  json += "\"products\":[";
  for (int i = 0; i < numProducts; i++) {
    json += "{";
    json += "\"id\":" + String(i) + ",";
    json += "\"tagID\":\"" + products[i].tagID + "\",";
    json += "\"name\":\"" + products[i].name + "\",";
    json += "\"price\":\"" + String(products[i].price, 2) + "\",";
    json += "\"stock\":" + String(products[i].stock) + ",";
    json += "\"quantity\":" + String(products[i].quantity) + ",";
    json += "\"subtotal\":\"" + String(products[i].quantity * products[i].price, 2) + "\"";
    json += "}";
    if (i < numProducts - 1) json += ",";
  }
  json += "]}";
  server.send(200, "application/json", json);
}

void handleAddOrUpdateProduct() {
  if (!server.hasArg("tag") || !server.hasArg("name") || !server.hasArg("price") || !server.hasArg("stock")) {
    server.send(400, "text/plain", "Missing fields");
    return;
  }

  String tag = server.arg("tag");
  tag.toUpperCase();
  tag.trim();
  tag.replace("\"", "");

  String name = server.arg("name");
  name.trim();
  name.replace("\"", "");

  double price = server.arg("price").toDouble();
  int stock = server.arg("stock").toInt();

  if (tag.length() == 0 || name.length() == 0 || price <= 0 || stock < 0) {
    server.send(400, "text/plain", "Invalid input values");
    return;
  }

  // Update existing product if tag already exists
  for (int i = 0; i < numProducts; i++) {
    if (products[i].tagID == tag) {
      totalBill -= (products[i].quantity * products[i].price);
      products[i].name = name;
      products[i].price = price;
      products[i].stock = stock;
      totalBill += (products[i].quantity * products[i].price);

      saveProductsToEEPROM();
      updateOledDisplay("Updated & Saved:", name);
      triggerBuzzer(200);
      scheduleOledRevert(1500);
      server.send(200, "text/plain", "Product Updated & Saved to EEPROM!");
      return;
    }
  }

  if (numProducts >= MAX_PRODUCTS) {
    server.send(400, "text/plain", "Product limit (20) reached!");
    return;
  }

  products[numProducts].tagID = tag;
  products[numProducts].name = name;
  products[numProducts].price = price;
  products[numProducts].stock = stock;
  products[numProducts].quantity = 0;
  numProducts++;

  saveProductsToEEPROM();
  updateOledDisplay("Saved to EEPROM:", name);
  triggerBuzzer(200);
  scheduleOledRevert(1500);
  server.send(200, "text/plain", "New Product Saved to EEPROM!");
}

void handleDeleteProduct() {
  if (!server.hasArg("id")) {
    server.send(400, "text/plain", "Missing ID");
    return;
  }

  int id = server.arg("id").toInt();
  if (id < 0 || id >= numProducts) {
    server.send(400, "text/plain", "Invalid ID");
    return;
  }

  String deletedName = products[id].name;
  totalBill -= (products[id].quantity * products[id].price);
  totalItems -= products[id].quantity;

  // Shift remaining products left
  for (int i = id; i < numProducts - 1; i++) {
    products[i] = products[i + 1];
  }
  numProducts--;

  saveProductsToEEPROM();
  updateOledDisplay("Tag Deleted:", deletedName);
  triggerBuzzer(250);
  scheduleOledRevert(1500);
  server.send(200, "text/plain", "Product Deleted from EEPROM!");
}

void handleEraseEeprom() {
  eraseAllProductsFromEEPROM();
  updateOledDisplay("EEPROM Erased!", "All Tags Cleared");
  triggerBuzzer(400);
  scheduleOledRevert(1500);
  server.send(200, "text/plain", "All saved RFID tags erased from EEPROM!");
}

void handleRootPage() {
  String page;
  page.reserve(16500);

  page += "<!DOCTYPE html><html lang='en'><head>";
  page += "<meta charset='UTF-8'><meta name='viewport' content='width=device-width, initial-scale=1.0, user-scalable=no'>";
  page += "<title>Smart Robotic Cart</title>";
  page += "<style>";
  page += "* { box-sizing: border-box; }";
  page += "body { font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, sans-serif; background-color: #f0f2f5; margin: 0; padding: 15px; color: #1a1a1a; }";
  page += ".dashboard { max-width: 1050px; margin: 0 auto; background: #ffffff; border-radius: 16px; box-shadow: 0 4px 24px rgba(0,0,0,0.08); overflow: hidden; }";
  page += ".header { background: #1a202c; color: white; padding: 22px 20px; text-align: center; border-bottom: 4px solid #3182ce; }";
  page += ".header h1 { margin: 0; font-size: 24px; font-weight: 700; }";
  page += ".header p { margin: 8px 0 0; font-size: 13px; color: #a0aec0; }";
  page += ".grid-layout { display: grid; grid-template-columns: 1fr 1.5fr; gap: 20px; padding: 20px; }";
  page += "@media(max-width: 820px) { .grid-layout { grid-template-columns: 1fr; } }";

  // Cards & Mode Selector
  page += ".card { background: #f8fafc; border: 1px solid #e2e8f0; border-radius: 14px; padding: 18px; margin-bottom: 20px; }";
  page += ".card-title { font-size: 15px; font-weight: 700; color: #2d3748; margin: 0 0 14px 0; text-transform: uppercase; letter-spacing: 0.5px; display: flex; justify-content: space-between; align-items: center; }";
  page += ".status-badge { font-size: 12px; padding: 4px 10px; border-radius: 20px; background: #ebf8ff; color: #2b6cb0; font-weight: 600; }";
  page += ".status-warn { background: #fff5f5; color: #c53030; }";
  page += ".mode-switch { display: flex; gap: 8px; margin-bottom: 12px; background: #e2e8f0; padding: 5px; border-radius: 10px; }";
  page += ".mode-btn { flex: 1; padding: 10px 8px; border: none; border-radius: 8px; font-size: 13px; font-weight: 700; cursor: pointer; background: transparent; color: #4a5568; transition: 0.2s; }";
  page += ".mode-btn.active { background: #3182ce; color: white; box-shadow: 0 2px 6px rgba(49,130,206,0.35); }";
  page += ".sensor-bar { display: flex; justify-content: space-between; align-items: center; background: #edf2f7; padding: 8px 12px; border-radius: 8px; font-size: 13px; font-weight: 600; color: #2d3748; margin-bottom: 10px; }";
  page += ".dist-val { color: #2b6cb0; font-weight: 700; }";

  // Robot D-Pad
  page += ".dpad { display: grid; grid-template-columns: repeat(3, 72px); grid-template-rows: repeat(3, 72px); gap: 10px; justify-content: center; margin: 12px 0; -webkit-user-select: none; user-select: none; transition: opacity 0.2s; }";
  page += ".dpad.disabled { opacity: 0.35; pointer-events: none; }";
  page += ".ctrl-btn { background: #2d3748; color: white; border: none; border-radius: 14px; font-size: 22px; font-weight: bold; cursor: pointer; display: flex; align-items: center; justify-content: center; box-shadow: 0 4px 6px rgba(0,0,0,0.15); touch-action: none; }";
  page += ".ctrl-btn:active, .ctrl-btn.pressed { background: #3182ce; transform: scale(0.95); }";
  page += ".ctrl-stop { background: #e53e3e; font-size: 13px; }";

  // Speed Slider Styling
  page += ".speed-box { background: #edf2f7; padding: 12px; border-radius: 10px; margin-top: 12px; }";
  page += ".speed-header { display: flex; justify-content: space-between; font-size: 13px; font-weight: 600; color: #2d3748; margin-bottom: 6px; }";
  page += "input[type='range'] { width: 100%; accent-color: #3182ce; cursor: pointer; }";

  // Form Styling
  page += ".form-group { margin-bottom: 12px; }";
  page += ".form-group label { display: block; font-size: 12px; font-weight: 600; color: #4a5568; margin-bottom: 4px; }";
  page += ".form-row { display: flex; gap: 8px; }";
  page += "input[type='text'], input[type='number'] { width: 100%; padding: 10px; border: 1px solid #cbd5e0; border-radius: 8px; font-size: 14px; font-family: inherit; }";
  page += ".btn-fetch { background: #4a5568; color: white; border: none; border-radius: 8px; padding: 0 12px; font-size: 12px; font-weight: 600; cursor: pointer; white-space: nowrap; }";
  page += ".btn-submit { width: 100%; background: #3182ce; color: white; border: none; padding: 12px; border-radius: 8px; font-weight: 700; font-size: 14px; cursor: pointer; margin-top: 5px; }";
  page += ".btn-erase { width: 100%; background: #c53030; color: white; border: none; padding: 10px; border-radius: 8px; font-weight: 700; font-size: 13px; cursor: pointer; margin-top: 8px; }";
  page += ".tag-banner { background: #edf2f7; padding: 8px 12px; border-radius: 8px; font-size: 12px; color: #2d3748; margin-bottom: 12px; display: flex; justify-content: space-between; align-items: center; }";

  // Table Styling
  page += "table { width: 100%; border-collapse: collapse; background: white; border-radius: 10px; overflow: hidden; }";
  page += "th, td { padding: 12px 6px; text-align: center; border-bottom: 1px solid #edf2f7; }";
  page += "th { background: #edf2f7; color: #4a5568; font-weight: 600; text-transform: uppercase; font-size: 11px; }";
  page += ".item-name { font-weight: 600; color: #2d3748; text-align: left; font-size: 14px; }";
  page += ".stock-badge { display: inline-block; padding: 3px 8px; border-radius: 12px; font-size: 12px; font-weight: 600; background: #e6fffa; color: #234e52; }";
  page += ".stock-low { background: #fff5f5; color: #c53030; }";
  page += ".btn-group { display: flex; justify-content: center; gap: 5px; }";
  page += ".btn { display: inline-flex; align-items: center; justify-content: center; width: 30px; height: 30px; border: none; border-radius: 8px; font-size: 15px; font-weight: bold; color: white; cursor: pointer; }";
  page += ".btn-add { background: #38a169; }";
  page += ".btn-sub { background: #e53e3e; }";
  page += ".btn-del { background: #718096; font-size: 13px; }";
  page += ".summary-card { background: #edf2f7; border-radius: 12px; padding: 18px; margin-top: 15px; display: flex; justify-content: space-between; align-items: center; }";
  page += ".total-amt { color: #3182ce; font-size: 28px; font-weight: 700; }";
  page += ".actions { display: flex; justify-content: center; gap: 12px; padding: 0 20px 25px; flex-wrap: wrap; }";
  page += ".action-btn { text-decoration: none; border: none; cursor: pointer; padding: 12px 22px; border-radius: 10px; font-weight: 600; font-size: 14px; color: white; flex: 1; text-align: center; min-width: 140px; }";
  page += ".btn-pay { background: #d69e2e; }";
  page += ".btn-clear { background: #e53e3e; }";
  page += ".btn-csv { background: #4a5568; }";
  page += "</style></head><body>";

  page += "<div class='dashboard'>";
  page += "<div class='header'>";
  page += "<h1>🤖 Smart Robotic Shopping Cart</h1>";
  page += "<p>IP: " + WiFi.localIP().toString() + " &bull; <span id='clock'>" + getFormattedDateTime() + "</span></p>";
  page += "</div>";

  page += "<div class='grid-layout'>";

  // --- LEFT COLUMN: ROBOT CONTROLLER + MODE SELECTOR + ADD/ERASE EEPROM FORM ---
  page += "<div>";

  // 1. Robot Navigation & Mode Selection Card
  page += "<div class='card'>";
  page += "<div class='card-title'><span>🕹️ Robot Control</span><span id='bot-status' class='status-badge'>" + currentRobotState + "</span></div>";

  // Mode Selector Buttons
  page += "<div class='mode-switch'>";
  page += "<button id='btn-manual' class='mode-btn " + String(!autoFollowMode ? "active" : "") + "' onclick=\"setMode('MANUAL')\">🎮 Manual D-Pad</button>";
  page += "<button id='btn-auto' class='mode-btn " + String(autoFollowMode ? "active" : "") + "' onclick=\"setMode('AUTO')\">🚶 Ultrasonic Follow</button>";
  page += "</div>";

  // Live Ultrasonic Distance Bar
  page += "<div class='sensor-bar'>";
  page += "<span>📡 Ultrasonic Distance:</span>";
  page += "<span id='us-dist' class='dist-val'>" + String(currentDistanceCm >= 999 ? "Out of Range" : String(currentDistanceCm) + " cm") + "</span>";
  page += "</div>";

  // Manual D-Pad (Forward checks ultrasonic obstacle)
  page += "<div id='dpad-box' class='dpad " + String(autoFollowMode ? "disabled" : "") + "'>";
  page += "<div></div>";
  page += "<button class='ctrl-btn' onpointerdown=\"move('F')\" onpointerup=\"move('S')\" onpointerleave=\"move('S')\" onpointercancel=\"move('S')\">▲</button>";
  page += "<div></div>";
  page += "<button class='ctrl-btn' onpointerdown=\"move('L')\" onpointerup=\"move('S')\" onpointerleave=\"move('S')\" onpointercancel=\"move('S')\">◀</button>";
  page += "<button class='ctrl-btn ctrl-stop' onclick=\"move('S')\">STOP</button>";
  page += "<button class='ctrl-btn' onpointerdown=\"move('R')\" onpointerup=\"move('S')\" onpointerleave=\"move('S')\" onpointercancel=\"move('S')\">▶</button>";
  page += "<div></div>";
  page += "<button class='ctrl-btn' onpointerdown=\"move('B')\" onpointerup=\"move('S')\" onpointerleave=\"move('S')\" onpointercancel=\"move('S')\">▼</button>";
  page += "<div></div>";
  page += "</div>";

  // Speed Control Slider
  page += "<div class='speed-box'>";
  page += "<div class='speed-header'><span>🐢 Motor Speed Control</span><span id='speed-val'>" + String(motorSpeed) + " / 255</span></div>";
  page += "<input type='range' id='speed-slider' min='80' max='255' value='" + String(motorSpeed) + "' oninput='updateSpeedLabel(this.value)' onchange='setSpeed(this.value)'>";
  page += "</div>";
  page += "</div>";

  // 2. Register New RFID Card / Product Form (Saved to EEPROM)
  page += "<div class='card' style='margin-bottom:0;'>";
  page += "<div class='card-title'><span>🏷️ Add / Edit RFID Card (EEPROM)</span></div>";
  page += "<div class='tag-banner'><span>Last Scanned UID: <strong id='last-tag' style='color:#3182ce;'>" + lastScannedTag + "</strong></span>";
  page += "<button class='btn-fetch' type='button' onclick='useLastTag()'>Use UID</button></div>";

  page += "<div class='form-group'><label>RFID Card Tag UID</label>";
  page += "<input type='text' id='p-tag' placeholder='Scan tag & click Use UID'></div>";

  page += "<div class='form-group'><label>Product Name</label>";
  page += "<input type='text' id='p-name' placeholder='e.g. Sugar (1KG)'></div>";

  page += "<div class='form-row'>";
  page += "<div class='form-group' style='flex:1;'><label>Price (₹)</label><input type='number' step='0.01' id='p-price' placeholder='45.00'></div>";
  page += "<div class='form-group' style='flex:1;'><label>Stock Qty</label><input type='number' id='p-stock' placeholder='20'></div>";
  page += "</div>";

  page += "<button class='btn-submit' onclick='saveProduct()'>💾 Save Product to EEPROM</button>";
  page += "<button class='btn-erase' onclick='eraseAllEeprom()'>🧹 Erase All Saved RFID Tags (EEPROM)</button>";
  page += "<p id='form-msg' style='text-align:center; font-size:12px; margin:8px 0 0; font-weight:600; color:#38a169;'></p>";
  page += "</div>";

  page += "</div>"; // End Left Column

  // --- RIGHT COLUMN: SHOPPING CART & STOCK TABLE ---
  page += "<div>";
  page += "<div class='card' style='margin-bottom:0;'>";
  page += "<div class='card-title'><span>🛒 Store Stock & Cart Inventory</span></div>";
  page += "<table><thead><tr><th style='text-align:left'>Product & UID</th><th>Stock</th><th>In Cart</th><th>Total</th><th>Action</th></tr></thead>";
  page += "<tbody id='product-tbody'></tbody></table>";

  page += "<div class='summary-card'>";
  page += "<div><span style='font-size: 12px; color: #718096; text-transform: uppercase; font-weight:700;'>Cart Summary</span><h3 style='margin: 4px 0 0;' id='total-items'>" + String(totalItems) + " Items</h3></div>";
  page += "<div class='total-amt'>₹<span id='total-bill'>" + String(totalBill, 2) + "</span></div>";
  page += "</div>";
  page += "</div>";
  page += "</div>"; // End Right Column

  page += "</div>"; // End Grid

  // --- BOTTOM ACTIONS ---
  page += "<div class='actions'>";
  page += "<a id='upi-link' class='action-btn btn-pay' href='upi://pay?pa=8830584864@ybl&pn=Smart%20Shopping%20Cart&mc=1234&tid=00001&tr=1234567890&tn=Payment%20for%20shopping&am=" + String(totalBill, 2) + "'>💳 Pay via UPI</a>";
  page += "<button class='action-btn btn-clear' onclick=\"updateItem('/clear-cart')\">🗑️ Clear Cart</button>";
  page += "<a class='action-btn btn-csv' href='/download-csv'>📥 Download CSV</a>";
  page += "</div>";

  // --- JAVASCRIPT ---
  page += "<script>";
  page += "let activeDir = 'S';";
  page += "let productsCache = [];";

  page += "function setMode(m) {";
  page += "  fetch('/mode?set=' + m).then(r => r.text()).then(mode => {";
  page += "    applyModeUI(mode);";
  page += "    refreshCart();";
  page += "  });";
  page += "}";

  page += "function applyModeUI(mode) {";
  page += "  const isAuto = (mode === 'AUTO');";
  page += "  document.getElementById('btn-manual').classList.toggle('active', !isAuto);";
  page += "  document.getElementById('btn-auto').classList.toggle('active', isAuto);";
  page += "  document.getElementById('dpad-box').classList.toggle('disabled', isAuto);";
  page += "}";

  page += "function updateStatusBadge(st) {";
  page += "  const el = document.getElementById('bot-status');";
  page += "  el.innerText = st;";
  page += "  el.classList.toggle('status-warn', st.includes('OBSTACLE'));";
  page += "}";

  page += "function move(dir) {";
  page += "  if (dir === activeDir && dir !== 'S') return;";
  page += "  activeDir = dir;";
  page += "  fetch('/move?dir=' + dir).then(r => r.text()).then(st => {";
  page += "    updateStatusBadge(st);";
  page += "    if (st.includes('OBSTACLE')) activeDir = 'S';";
  page += "  });";
  page += "}";

  page += "function updateSpeedLabel(val) {";
  page += "  document.getElementById('speed-val').innerText = val + ' / 255';";
  page += "}";

  page += "function setSpeed(val) {";
  page += "  fetch('/speed?val=' + val);";
  page += "}";

  page += "function updateItem(url) {";
  page += "  fetch(url).then(() => refreshCart());";
  page += "}";

  page += "function useLastTag() {";
  page += "  const t = document.getElementById('last-tag').innerText;";
  page += "  if (t !== 'NONE') document.getElementById('p-tag').value = t;";
  page += "}";

  page += "function fillEditById(idx) {";
  page += "  const p = productsCache[idx];";
  page += "  if (!p) return;";
  page += "  document.getElementById('p-tag').value = p.tagID;";
  page += "  document.getElementById('p-name').value = p.name;";
  page += "  document.getElementById('p-price').value = p.price;";
  page += "  document.getElementById('p-stock').value = p.stock;";
  page += "}";

  page += "function showFormMsg(text, isErr = false) {";
  page += "  const msg = document.getElementById('form-msg');";
  page += "  msg.style.color = isErr ? '#c53030' : '#38a169';";
  page += "  msg.innerText = text;";
  page += "  setTimeout(() => msg.innerText = '', 3500);";
  page += "}";

  page += "function saveProduct() {";
  page += "  const tag = encodeURIComponent(document.getElementById('p-tag').value);";
  page += "  const name = encodeURIComponent(document.getElementById('p-name').value);";
  page += "  const price = encodeURIComponent(document.getElementById('p-price').value);";
  page += "  const stock = encodeURIComponent(document.getElementById('p-stock').value);";
  page += "  fetch(`/add-product?tag=${tag}&name=${name}&price=${price}&stock=${stock}`)";
  page += "    .then(async r => ({ ok: r.ok, text: await r.text() }))";
  page += "    .then(res => {";
  page += "      showFormMsg(res.text, !res.ok);";
  page += "      if (res.ok) {";
  page += "        document.getElementById('p-tag').value = '';";
  page += "        document.getElementById('p-name').value = '';";
  page += "        document.getElementById('p-price').value = '';";
  page += "        document.getElementById('p-stock').value = '';";
  page += "        refreshCart();";
  page += "      }";
  page += "    });";
  page += "}";

  page += "function deleteProduct(id) {";
  page += "  if (!confirm('Delete this RFID product from EEPROM?')) return;";
  page += "  fetch('/delete-product?id=' + id).then(r => r.text()).then(res => {";
  page += "    showFormMsg(res, true);";
  page += "    refreshCart();";
  page += "  });";
  page += "}";

  page += "function eraseAllEeprom() {";
  page += "  if (!confirm('Erase ALL saved RFID tags from ESP32 EEPROM? This cannot be undone.')) return;";
  page += "  fetch('/erase-eeprom').then(r => r.text()).then(res => {";
  page += "    showFormMsg(res, true);";
  page += "    refreshCart();";
  page += "  });";
  page += "}";

  page += "function refreshCart() {";
  page += "  fetch('/cart-data').then(r => r.json()).then(data => {";
  page += "    productsCache = data.products;";
  page += "    document.getElementById('clock').innerText = data.time;";
  page += "    document.getElementById('total-items').innerText = data.totalItems + ' Items';";
  page += "    document.getElementById('total-bill').innerText = data.totalBill;";
  page += "    updateStatusBadge(data.robotState);";
  page += "    document.getElementById('last-tag').innerText = data.lastTag;";
  page += "    document.getElementById('us-dist').innerText = (data.distance >= 999) ? 'Out of Range' : (data.distance + ' cm');";
  page += "    applyModeUI(data.mode);";
  page += "    document.getElementById('upi-link').href = 'upi://pay?pa=8830584864@ybl&pn=Smart%20Shopping%20Cart&mc=1234&tid=00001&tr=1234567890&tn=Payment%20for%20shopping&am=' + data.totalBill;";
  page += "    let rows = '';";
  page += "    if (data.products.length === 0) {";
  page += "      rows = `<tr><td colspan='5' style='padding:24px;color:#718096;font-size:13px;'>No RFID products saved in EEPROM yet.<br>Scan an RFID tag and register it on the left.</td></tr>`;";
  page += "    } else {";
  page += "      data.products.forEach((p, idx) => {";
  page += "        const stockClass = p.stock > 0 ? 'stock-badge' : 'stock-badge stock-low';";
  page += "        rows += `<tr>";
  page += "          <td class='item-name' onclick='fillEditById(${idx})' style='cursor:pointer;' title='Click to edit'>${p.name}<br><small style='color:#718096;font-weight:400;'>₹${p.price} &bull; <span style='font-family:monospace;'>${p.tagID}</span></small></td>";
  page += "          <td><span class='${stockClass}'>${p.stock} left</span></td>";
  page += "          <td><strong>${p.quantity}</strong></td>";
  page += "          <td>₹${p.subtotal}</td>";
  page += "          <td><div class='btn-group'>";
  page += "            <button class='btn btn-add' onclick=\"updateItem('/item?id=${p.id}&change=1')\">+</button>";
  page += "            <button class='btn btn-sub' onclick=\"updateItem('/item?id=${p.id}&change=-1')\">-</button>";
  page += "            <button class='btn btn-del' title='Delete from EEPROM' onclick='deleteProduct(${p.id})'>✕</button>";
  page += "          </div></td>";
  page += "        </tr>`;";
  page += "      });";
  page += "    }";
  page += "    document.getElementById('product-tbody').innerHTML = rows;";
  page += "  }).catch(() => {});";
  page += "}";
  page += "refreshCart();";
  page += "setInterval(refreshCart, 1000);";
  page += "</script>";

  page += "</div></body></html>";

  server.send(200, "text/html", page);
}

void handleItemChange() {
  if (!server.hasArg("id") || !server.hasArg("change")) {
    server.send(400, "text/plain", "Bad Request");
    return;
  }

  int id = server.arg("id").toInt();
  int change = server.arg("change").toInt();

  if (id >= 0 && id < numProducts) {
    if (change == 1) {
      if (products[id].stock > 0) {
        products[id].quantity++;
        products[id].stock--;
        totalBill += products[id].price;
        totalItems++;
        updateOledDisplay(products[id].name + " Added", "Stock Left: " + String(products[id].stock));
        triggerBuzzer(200);
      } else {
        updateOledDisplay(products[id].name, "OUT OF STOCK!");
        triggerBuzzer(400);
      }
    } else if (change == -1 && products[id].quantity > 0) {
      products[id].quantity--;
      products[id].stock++;
      totalBill -= products[id].price;
      totalItems--;
      updateOledDisplay(products[id].name + " Removed", "Stock Left: " + String(products[id].stock));
      triggerBuzzer(200);
    }
  }
  scheduleOledRevert(1500);
  server.send(200, "text/plain", "OK");
}

void handleClearCart() {
  for (int i = 0; i < numProducts; i++) {
    products[i].stock += products[i].quantity;
    products[i].quantity = 0;
  }
  totalBill = 0.0;
  totalItems = 0;
  updateOledDisplay("Cart Cleared!", "Stock Restored");
  triggerBuzzer(300);
  scheduleOledRevert(1500);
  server.send(200, "text/plain", "OK");
}

void handleRfidTag() {
  if (!mfrc522.PICC_IsNewCardPresent() || !mfrc522.PICC_ReadCardSerial()) {
    return;
  }

  String content = "";
  for (byte i = 0; i < mfrc522.uid.size; i++) {
    content.concat(String(mfrc522.uid.uidByte[i] < 0x10 ? " 0" : " "));
    content.concat(String(mfrc522.uid.uidByte[i], HEX));
  }
  content.toUpperCase();
  content.trim();

  mfrc522.PICC_HaltA();
  mfrc522.PCD_StopCrypto1();

  lastScannedTag = content;
  Serial.print("Scanned RFID Tag ID: ");
  Serial.println(content);

  bool validTag = false;
  int actionPinState = digitalRead(ADD_REMOVE_PIN);

  for (int i = 0; i < numProducts; i++) {
    if (content == products[i].tagID) {
      if (actionPinState == HIGH) {
        if (products[i].stock > 0) {
          products[i].quantity++;
          products[i].stock--;
          totalBill += products[i].price;
          totalItems++;
          updateOledDisplay(products[i].name + " Added", "Rs " + String(products[i].price, 2));
          triggerBuzzer(250);
        } else {
          updateOledDisplay(products[i].name, "OUT OF STOCK!");
          triggerBuzzer(500);
        }
      } else {
        if (products[i].quantity > 0) {
          products[i].quantity--;
          products[i].stock++;
          totalBill -= products[i].price;
          totalItems--;
          updateOledDisplay(products[i].name + " Removed", "In Cart: " + String(products[i].quantity));
          triggerBuzzer(250);
        } else {
          updateOledDisplay("Item Not In Cart", products[i].name);
          triggerBuzzer(400);
        }
      }
      validTag = true;
      break;
    }
  }

  if (!validTag) {
    updateOledDisplay("New Tag Scanned!", content);
    triggerBuzzer(400);
  }

  scheduleOledRevert(1500);
}

void triggerBuzzer(unsigned long durationMs) {
  digitalWrite(BUZZER_PIN, HIGH);
  buzzerOffTime = millis() + durationMs;
  buzzerActive = true;
}

void scheduleOledRevert(unsigned long delayMs) {
  oledRevertTime = millis() + delayMs;
  oledNeedsRevert = true;
}

void handleNonBlockingTimers() {
  unsigned long now = millis();
  if (buzzerActive && now >= buzzerOffTime) {
    digitalWrite(BUZZER_PIN, LOW);
    buzzerActive = false;
  }
  if (oledNeedsRevert && now >= oledRevertTime) {
    oledNeedsRevert = false;
    updateOledIdleState();
  }
}

void handleCsvDownload() {
  String csvContent = "Tag ID,Item,Stock Remaining,Cart Quantity,Unit Price,Total Cost\n";
  for (int i = 0; i < numProducts; i++) {
    if (products[i].quantity > 0) {
      csvContent += products[i].tagID + "," + products[i].name + "," + String(products[i].stock) + "," + String(products[i].quantity) + "," + String(products[i].price, 2) + "," + String(products[i].quantity * products[i].price, 2) + "\n";
    }
  }
  csvContent += "Grand Total,,," + String(totalItems) + ",," + String(totalBill, 2) + "\n";

  server.sendHeader("Content-Disposition", "attachment; filename=cart_summary.csv");
  server.send(200, "text/csv", csvContent);
}