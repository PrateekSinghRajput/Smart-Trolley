#include <SPI.h>
#include <MFRC522.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Wire.h>

#define SS_PIN 2
#define RST_PIN 15
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define SCREEN_ADDRESS 0x3C

const int tableLedPins[4] = {25, 26, 27, 14};
const int buzzerPin = 12;
const int startButtonPin = 33;

struct MenuItem {
  String uid;
  String name;
  double price;
};

struct TableOrder {
  bool hasOrder;
  bool orderReady;
  double totalCost;
  int totalItems;
  int quantities[5];
};

// --- MENU CONFIGURATION ---
MenuItem menuItems[] = {
  { "13 DF E6 13", "Dal Makhani", 180.00 },
  { "73 77 EE 13", "Naan Bread", 50.00 },
  { "C3 83 EA 13", "Paneer Tikka", 220.00 },
  { "C3 6E 92 13", "Cold Drink", 40.00 },
  { "E3 6D A6 13", "Ice Cream", 80.00 }
};
const int numMenuItems = sizeof(menuItems) / sizeof(menuItems[0]);

TableOrder tables[4];
int selectedTable = 0; 
int currentTable = -1; 
bool tableConfirmed = false; 

MFRC522 mfrc522(SS_PIN, RST_PIN);
WebServer server(80);
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// --- WIFI CONFIGURATION ---
// STRICTLY CASE SENSITIVE. Check exact spacing and capitalization on your phone.
const char* ssid = "JDE";
const char* password = "JDE12345678";

// --- HELPER FUNCTIONS ---

String readRFIDTag() {
  String content = "";
  for (byte i = 0; i < mfrc522.uid.size; i++) {
    if (mfrc522.uid.uidByte[i] < 0x10) content += "0";
    content += String(mfrc522.uid.uidByte[i], HEX);
    if (i < mfrc522.uid.size - 1) content += " ";
  }
  content.toUpperCase();
  Serial.println("RFID Scanned UID: " + content);
  return content;
}

void beep(int duration) {
  digitalWrite(buzzerPin, HIGH);
  delay(duration);
  digitalWrite(buzzerPin, LOW);
}

void showTempMessage(String line1, String line2, int delayMs) {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println(line1);
  display.setTextSize(2);
  display.setCursor(0, 20);
  display.println(line2);
  display.display();
  beep(100);
  delay(delayMs);
}

void calculateTableTotals(int tableNum) {
  TableOrder& table = tables[tableNum];
  table.totalCost = 0.0;
  table.totalItems = 0;
  for (int i = 0; i < numMenuItems; i++) {
    table.totalCost += table.quantities[i] * menuItems[i].price;
    table.totalItems += table.quantities[i];
  }
}

void resetTable(int tableNum) {
  TableOrder& table = tables[tableNum];
  table.hasOrder = false;
  table.orderReady = false;
  table.totalCost = 0.0;
  table.totalItems = 0;
  for (int i = 0; i < numMenuItems; i++) {
    table.quantities[i] = 0;
  }
  digitalWrite(tableLedPins[tableNum], LOW);
  Serial.printf("Table %d reset.\n", tableNum + 1);
}

// --- DISPLAY LOGIC ---
void updateMainDisplay() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  if (!tableConfirmed) {
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.println(F("SELECT TABLE:"));
    
    display.setTextSize(2);
    display.setCursor(40, 20);
    display.print(selectedTable + 1); 

    display.setTextSize(1);
    display.setCursor(0, 45);
    display.println(F("Tap: Change"));
    display.setCursor(0, 55);
    display.println(F("Hold: CONFIRM"));
  } 
  else {
    TableOrder& table = tables[currentTable];
    
    display.setTextSize(2);
    display.setCursor(0, 0);
    display.print(F("Table "));
    display.print(currentTable + 1);
    
    display.setTextSize(1);
    display.setCursor(90, 5);
    if(table.orderReady) display.print(F("RDY"));
    else display.print(F("ON"));

    display.drawLine(0, 18, 128, 18, SSD1306_WHITE);

    display.setCursor(0, 25);
    display.print(F("Items: "));
    display.println(table.totalItems);
    
    display.setCursor(0, 40);
    display.setTextSize(2);
    display.print(F("Rs: "));
    display.println(table.totalCost, 0);
  }
  display.display();
}

// --- INPUT LOGIC ---
void handleButton() {
  static unsigned long pressStartTime = 0;
  static bool isPressing = false;

  int btnState = digitalRead(startButtonPin);

  if (btnState == LOW && !isPressing) {
    isPressing = true;
    pressStartTime = millis();
    delay(50); // Debounce
  }

  if (btnState == HIGH && isPressing) {
    isPressing = false;
    unsigned long duration = millis() - pressStartTime;

    if (duration < 1000) { 
      // SHORT PRESS
      if (!tableConfirmed) {
        selectedTable = (selectedTable + 1) % 4;
        Serial.printf("Selecting Table: %d\n", selectedTable + 1);
      } else {
         showTempMessage("WiFi IP:", WiFi.localIP().toString().substring(8), 1500);
      }
    } 
    else { 
      // LONG PRESS
      if (!tableConfirmed) {
        currentTable = selectedTable;
        tableConfirmed = true;
        resetTable(currentTable);
        tables[currentTable].hasOrder = true;
        
        Serial.printf("Table %d CONFIRMED.\n", currentTable + 1);
        showTempMessage("TABLE SET", "SCAN MENU", 1000);
      } else {
        resetTable(currentTable);
        tableConfirmed = false;
        
        Serial.printf("Table %d FREED.\n", currentTable + 1);
        showTempMessage("TABLE", "CLEARED", 1000);
      }
    }
  }
}

void handleMenuItemScan(String uid) {
  if (!tableConfirmed) {
    Serial.println("Scan ignored: No table selected.");
    showTempMessage("ERROR", "Set Table!", 1000);
    return;
  }

  bool found = false;
  for (int i = 0; i < numMenuItems; i++) {
    if (uid == menuItems[i].uid) {
      tables[currentTable].quantities[i]++;
      calculateTableTotals(currentTable);
      
      Serial.printf("Added to Table %d: %s (Rs %.2f)\n", currentTable + 1, menuItems[i].name.c_str(), menuItems[i].price);
      showTempMessage("ADDED:", menuItems[i].name, 500);
      
      found = true;
      break;
    }
  }
  
  if (!found) {
    Serial.println("Scan failed: Invalid Card.");
    showTempMessage("INVALID", "CARD", 800);
  }
}

// --- WEB SERVER (MODERN DASHBOARD) ---
void handleRoot() {
  String page = "<!DOCTYPE html><html lang='en'><head>";
  page += "<meta charset='UTF-8'><meta name='viewport' content='width=device-width, initial-scale=1.0'>";
  page += "<title>Kitchen POS Dashboard</title>";
  page += "<link href='https://fonts.googleapis.com/css2?family=Poppins:wght@300;400;600&display=swap' rel='stylesheet'>";
  page += "<style>";
  page += "body { font-family: 'Poppins', sans-serif; background: #f4f7f6; color: #333; margin: 0; padding: 20px; }";
  page += "h1 { text-align: center; color: #2c3e50; font-weight: 600; margin-bottom: 30px; }";
  page += ".grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(280px, 1fr)); gap: 20px; max-width: 1200px; margin: auto; }";
  page += ".card { background: #fff; border-radius: 12px; padding: 20px; box-shadow: 0 8px 15px rgba(0,0,0,0.05); transition: transform 0.3s ease; }";
  page += ".card:hover { transform: translateY(-5px); }";
  page += ".card h2 { margin-top: 0; display: flex; justify-content: space-between; align-items: center; border-bottom: 2px solid #f0f0f0; padding-bottom: 10px; font-size: 1.5rem;}";
  page += ".badge { padding: 5px 12px; border-radius: 20px; font-size: 0.8rem; font-weight: 600; }";
  page += ".empty { background: #e0e0e0; color: #555; }";
  page += ".cooking { background: #f39c12; color: #fff; }";
  page += ".ready { background: #2ecc71; color: #fff; }";
  page += ".items { margin: 15px 0; font-size: 0.95rem; min-height: 100px; }";
  page += ".item-row { display: flex; justify-content: space-between; border-bottom: 1px dashed #eee; padding: 5px 0; }";
  page += ".total { font-weight: 600; font-size: 1.2rem; color: #e74c3c; text-align: right; margin-top: 15px; }";
  page += ".btn { display: block; width: 100%; text-align: center; background: #3498db; color: #fff; padding: 12px; border-radius: 8px; text-decoration: none; font-weight: 600; transition: 0.3s; box-sizing: border-box; margin-top: 15px; }";
  page += ".btn:hover { background: #2980b9; }";
  page += "</style>";
  page += "<script>setTimeout(function(){ location.reload(); }, 3000);</script>"; 
  page += "</head><body>";
  page += "<h1>🍳 Kitchen POS Dashboard</h1>";
  page += "<div class='grid'>";
  
  for (int i = 0; i < 4; i++) {
    page += "<div class='card'><h2>Table " + String(i+1);
    
    if (!tables[i].hasOrder) {
      page += "<span class='badge empty'>Empty</span></h2>";
      page += "<div class='items'><p style='color:#999; text-align:center; margin-top:30px;'>No orders yet.</p></div>";
    } else {
      if(tables[i].orderReady) {
         page += "<span class='badge ready'>Ready</span></h2>";
      } else {
         page += "<span class='badge cooking'>Cooking</span></h2>";
      }
      
      page += "<div class='items'>";
      for (int j = 0; j < numMenuItems; j++) {
        if (tables[i].quantities[j] > 0) {
          page += "<div class='item-row'><span>" + String(tables[i].quantities[j]) + "x " + menuItems[j].name + "</span>";
          page += "<span>Rs " + String(tables[i].quantities[j] * menuItems[j].price) + "</span></div>";
        }
      }
      page += "</div>";
      page += "<div class='total'>Total: Rs " + String(tables[i].totalCost) + "</div>";
      
      if(!tables[i].orderReady) {
        page += "<a class='btn' href='/ready?t=" + String(i) + "'>Mark as Ready</a>";
      }
    }
    page += "</div>"; 
  }
  
  page += "</div></body></html>";
  server.send(200, "text/html", page);
}

void handleReady() {
  if (server.hasArg("t")) {
    int t = server.arg("t").toInt();
    if (t >= 0 && t < 4) {
      tables[t].orderReady = true;
      digitalWrite(tableLedPins[t], HIGH);
      beep(500);
      Serial.printf("Web Action: Table %d marked as READY.\n", t + 1);
    }
  }
  server.sendHeader("Location", "/");
  server.send(303);
}

// --- SETUP & LOOP ---
void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n--- Restaurant POS Starting ---");
  
  SPI.begin();
  mfrc522.PCD_Init();
  
  pinMode(buzzerPin, OUTPUT);
  pinMode(startButtonPin, INPUT_PULLUP);
  for (int i = 0; i < 4; i++) {
    pinMode(tableLedPins[i], OUTPUT);
    digitalWrite(tableLedPins[i], LOW);
  }
  
  Wire.begin(21, 22);
  if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    Serial.println(F("SSD1306 Fail"));
    for(;;);
  }
  display.clearDisplay();

  // --- NEW, ROBUST WIFI LOGIC ---
  WiFi.mode(WIFI_STA); // Force Station Mode (prevents AP issues)
  WiFi.begin(ssid, password);
  
  Serial.print("Connecting to WiFi network: ");
  Serial.println(ssid);
  showTempMessage("CONNECTING", "WIFI...", 100);
  
  int attempts = 0;
  // Try connecting for ~15 seconds maximum
  while (WiFi.status() != WL_CONNECTED && attempts < 30) { 
    delay(500); 
    Serial.print(".");
    attempts++;
  }
  
  // If it failed to connect, restart the ESP32 to try again cleanly
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("\nWiFi Connection Failed! Check SSID/Password or 2.4GHz network.");
    showTempMessage("WIFI ERROR", "RESTARTING", 2000);
    ESP.restart(); 
  }
  
  Serial.println("\nWiFi Connected!");
  Serial.print("IP Address for Dashboard: http://");
  Serial.println(WiFi.localIP());
  
  server.on("/", handleRoot);
  server.on("/ready", handleReady);
  server.begin();
  
  showTempMessage("WIFI OK", "IP ON SERIAL", 1500);
}

void loop() {
  server.handleClient();
  handleButton(); 
  
  if (mfrc522.PICC_IsNewCardPresent() && mfrc522.PICC_ReadCardSerial()) {
    handleMenuItemScan(readRFIDTag());
    mfrc522.PICC_HaltA();
    mfrc522.PCD_StopCrypto1();
  }
  
  updateMainDisplay();
}