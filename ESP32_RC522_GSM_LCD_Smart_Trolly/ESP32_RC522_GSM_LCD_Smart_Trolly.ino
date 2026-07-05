#include <SPI.h>
#include <MFRC522.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <ESP32WebServer.h>
#include <LiquidCrystal_I2C.h>
#include <Wire.h>
#include <SoftwareSerial.h>
#include <time.h>

#define SS_PIN 15
#define RST_PIN 2
#define ADD_REMOVE_PIN 14
#define SMS_BUTTON_PIN 27
#define RX_PIN 16
#define TX_PIN 17
#define LED_ADD 25
#define LED_REMOVE 33
#define BUZZER_PIN 26

const char* ssid = "JDE";
const char* password = "JDE123456789";

ESP32WebServer server(80);
MFRC522 mfrc522(SS_PIN, RST_PIN);
LiquidCrystal_I2C lcd(0x27, 16, 2);
SoftwareSerial gsmSerial(RX_PIN, TX_PIN);

String phoneNumber = "+919975617490";
double totalBill = 0.0;
int totalItems = 0;

struct Product {
  String tagID;
  String name;
  String urlName;
  double price;
  int quantity;
};

Product products[] = {
  { "C3 23 02 07", "Biscuit", "biscuit", 10.00, 0 },
  { "E3 4D DE 39", "Soap", "soap", 20.00, 0 },
  { "12 B9 65 06", "Rice (1KG)", "rice", 30.00, 0 },
  { "B5 F1 0A 05", "Tea (50g)", "tea", 40.00, 0 }
};

const int numProducts = sizeof(products) / sizeof(products[0]);

const char* ntpServer = "pool.ntp.org";
const long gmtOffset_sec = 5.5 * 3600;
const int daylightOffset_sec = 0;

void setupWifi();
void setupLcd();
void setupWebServer();
void setupPins();
void handleRootPage();
void handleRfidTag();
void handleItemChange(const String& urlName, int change);
void handlePhysicalSmsButton();
void handleSendSms();
void sendSmsToUser();
void updateLcdDisplay(const String& line1, const String& line2);
void updateLcdIdleState(); 
void flashLedsBuzzer(int ledPin);
void handleCsvDownload();
String getFormattedDateTime();

void setup() {
  Serial.begin(115200);
  SPI.begin();
  mfrc522.PCD_Init();
  setupPins();
  setupLcd();
  setupWifi();
  setupWebServer();
  // Initialize NTP
  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
  server.begin();
}

void loop() {
  server.handleClient();
  handleRfidTag();
  handlePhysicalSmsButton();
}

void setupPins() {
  pinMode(LED_ADD, OUTPUT);
  pinMode(LED_REMOVE, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(ADD_REMOVE_PIN, INPUT_PULLUP);
  pinMode(SMS_BUTTON_PIN, INPUT_PULLUP);
  gsmSerial.begin(9600);
}

void setupLcd() {
  lcd.init();
  lcd.backlight();
  updateLcdDisplay("WELCOME TO", "OUR PROJECTS");
  delay(2000);
  updateLcdIdleState(); 
}

void setupWifi() {
  updateLcdDisplay("Connecting to", "WiFi...");
  Serial.print("Connecting to WiFi...");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("");
  
  Serial.println("=================================");
  Serial.print("WiFi Connected! IP: ");
  Serial.println(WiFi.localIP());
  Serial.println("=================================");
  
  updateLcdDisplay("WiFi Connected", WiFi.localIP().toString());
  delay(1500);
  updateLcdIdleState(); 
}

void setupWebServer() {
  server.on("/", handleRootPage);
  server.on("/send-sms", handleSendSms);
  server.on("/download-csv", handleCsvDownload);

  for (int i = 0; i < numProducts; i++) {
    server.on("/increment/" + products[i].urlName, [=]() {
      handleItemChange(products[i].urlName, 1);
    });
    server.on("/decrement/" + products[i].urlName, [=]() {
      handleItemChange(products[i].urlName, -1);
    });
  }
}

String getFormattedDateTime() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) {
    return "Time Syncing...";
  }
  char timeStringBuff[50];
  strftime(timeStringBuff, sizeof(timeStringBuff), "%d %b %Y | %H:%M:%S", &timeinfo);
  return String(timeStringBuff);
}

// -------------------------------------------------------------
// SECURE & MODERN DASHBOARD HANDLER
// -------------------------------------------------------------
void handleRootPage() {
  Serial.println("Dashboard webpage requested by client.");

  server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.sendHeader("Expires", "-1");

  String page;
  page.reserve(6000); 

  page += "<!DOCTYPE html><html lang='en'><head>";
  page += "<meta charset='UTF-8'><meta name='viewport' content='width=device-width, initial-scale=1.0'>";
  page += "<meta http-equiv='refresh' content='5'>"; 
  page += "<title>Smart Cart Dashboard</title>";
  page += "<style>";
  page += "@import url('https://fonts.googleapis.com/css2?family=Inter:wght@400;600;700&display=swap');";
  page += "body { font-family: 'Inter', sans-serif; background-color: #f0f2f5; margin: 0; padding: 20px; color: #1a1a1a; }";
  page += ".dashboard { max-width: 900px; margin: 0 auto; background: #ffffff; border-radius: 16px; box-shadow: 0 4px 24px rgba(0,0,0,0.06); overflow: hidden; }";
  page += ".header { background: #1a202c; color: white; padding: 30px 20px; text-align: center; border-bottom: 4px solid #3182ce; }";
  page += ".header h1 { margin: 0; font-size: 28px; font-weight: 700; letter-spacing: -0.5px; }";
  page += ".header p { margin: 8px 0 0; font-size: 14px; color: #a0aec0; }";
  page += ".content { padding: 30px 20px; }";
  page += "table { width: 100%; border-collapse: collapse; margin-top: 10px; }";
  page += "th, td { padding: 16px 10px; text-align: center; border-bottom: 1px solid #edf2f7; }";
  page += "th { background: #f7fafc; color: #4a5568; font-weight: 600; text-transform: uppercase; font-size: 12px; letter-spacing: 1px; }";
  page += ".item-name { font-weight: 600; color: #2d3748; text-align: left; font-size: 16px; }";
  page += ".btn-group { display: flex; justify-content: center; gap: 12px; }";
  page += ".btn { display: inline-flex; align-items: center; justify-content: center; width: 36px; height: 36px; border: none; border-radius: 8px; font-size: 18px; font-weight: bold; color: white; cursor: pointer; text-decoration: none; transition: all 0.2s ease; box-shadow: 0 2px 4px rgba(0,0,0,0.1); }";
  page += ".btn-add { background: #38a169; }";
  page += ".btn-sub { background: #e53e3e; }";
  page += ".btn:hover { transform: translateY(-2px); box-shadow: 0 4px 8px rgba(0,0,0,0.15); filter: brightness(1.1); }";
  page += ".btn:active { transform: translateY(0); }";
  page += ".summary-card { background: #f7fafc; border-radius: 12px; padding: 25px; margin-top: 30px; display: flex; justify-content: space-between; align-items: center; border: 1px solid #e2e8f0; }";
  page += ".summary-card h2 { margin: 0; color: #2d3748; font-size: 24px; }";
  page += ".summary-card .total-amt { color: #3182ce; font-size: 32px; font-weight: 700; }";
  page += ".actions { display: flex; justify-content: center; gap: 15px; margin-top: 30px; flex-wrap: wrap; }";
  page += ".action-btn { text-decoration: none; padding: 14px 28px; border-radius: 10px; font-weight: 600; font-size: 15px; color: white; transition: 0.2s; box-shadow: 0 4px 6px rgba(0,0,0,0.1); }";
  page += ".action-btn:hover { transform: translateY(-2px); box-shadow: 0 6px 12px rgba(0,0,0,0.15); }";
  page += ".btn-pay { background: #d69e2e; }";
  page += ".btn-sms { background: #3182ce; }";
  page += ".btn-csv { background: #4a5568; }";
  page += "@media(max-width: 600px) { .summary-card { flex-direction: column; text-align: center; gap: 15px; } .action-btn { width: 100%; text-align: center; } th, td { padding: 12px 5px; font-size: 14px; } }";
  page += "</style></head><body>";
  
  page += "<div class='dashboard'>";
  
  page += "<div class='header'>";
  page += "<h1>🛒 Smart Shopping Cart</h1>";
  page += "<p>IP: " + WiFi.localIP().toString() + " &bull; " + getFormattedDateTime() + "</p>";
  page += "</div>";

  page += "<div class='content'>";
  
  page += "<table><thead><tr><th style='text-align:left'>Product</th><th>Quantity</th><th>Total (Rs)</th><th>Action</th></tr></thead><tbody>";

  for (int i = 0; i < numProducts; i++) {
    page += "<tr>";
    page += "<td class='item-name'>" + products[i].name + "<br><small style='color:#718096;font-weight:400;'>₹" + String(products[i].price, 2) + " / unit</small></td>";
    page += "<td><strong>" + String(products[i].quantity) + "</strong></td>";
    page += "<td>₹" + String(products[i].quantity * products[i].price, 2) + "</td>";
    page += "<td><div class='btn-group'>";
    page += "<a class='btn btn-add' href='/increment/" + products[i].urlName + "'>+</a>";
    page += "<a class='btn btn-sub' href='/decrement/" + products[i].urlName + "'>-</a>";
    page += "</div></td>";
    page += "</tr>";
  }
  page += "</tbody></table>";

  page += "<div class='summary-card'>";
  page += "<div><h2 style='font-size: 16px; color: #718096; text-transform: uppercase;'>Cart Summary</h2><h2 style='margin-top: 5px;'>" + String(totalItems) + " Items Selected</h2></div>";
  page += "<div class='total-amt'>₹" + String(totalBill, 2) + "</div>";
  page += "</div>";

  String upiLink = "upi://pay?pa=8830584864@ybl&pn=Smart%20Shopping%20Cart&mc=1234&tid=00001&tr=1234567890&tn=Payment%20for%20shopping&am=";
  upiLink += String(totalBill, 2);

  page += "<div class='actions'>";
  page += "<a class='action-btn btn-pay' href='" + upiLink + "'>💳 Pay via UPI</a>";
  page += "<a class='action-btn btn-sms' href='/send-sms'>📱 Send SMS Bill</a>";
  page += "<a class='action-btn btn-csv' href='/download-csv'>📥 Download CSV</a>";
  page += "</div>";

  page += "</div></div></body></html>";
  
  server.send(200, "text/html", page);
}

// -------------------------------------------------------------
// UPDATED: Show Added/Removed on LCD when using Web Buttons
// -------------------------------------------------------------
void handleItemChange(const String& urlName, int change) {
  for (int i = 0; i < numProducts; i++) {
    if (products[i].urlName == urlName) {
      if (change == 1) { // Item Added via Web
        products[i].quantity++;
        totalBill += products[i].price;
        totalItems++;
        
        // Show exactly what was added on the LCD
        updateLcdDisplay(products[i].name + " Added", "Price: Rs " + String(products[i].price, 2));
        flashLedsBuzzer(LED_ADD); 
        
      } else if (change == -1 && products[i].quantity > 0) { // Item Removed via Web
        products[i].quantity--;
        totalBill -= products[i].price;
        totalItems--;
        
        // Show exactly what was removed on the LCD
        updateLcdDisplay(products[i].name + " Removed", "");
        flashLedsBuzzer(LED_REMOVE); 
      }
      break;
    }
  }
  
  // Bring the LCD back to the main Totals screen 
  updateLcdIdleState(); 
  
  // Redirect back to the dashboard
  server.sendHeader("Location", "/");
  server.send(303);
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

  Serial.print("Scanned RFID Tag ID: ");
  Serial.println(content);

  bool validTag = false;
  int actionPinState = digitalRead(ADD_REMOVE_PIN);

  for (int i = 0; i < numProducts; i++) {
    if (content == products[i].tagID) {
      if (actionPinState == HIGH) {
        products[i].quantity++;
        totalBill += products[i].price;
        totalItems++;
        updateLcdDisplay(products[i].name + " Added", "Price: Rs " + String(products[i].price, 2));
        flashLedsBuzzer(LED_ADD);
      } else {  
        if (products[i].quantity > 0) {
          products[i].quantity--;
          totalBill -= products[i].price;
          totalItems--;
          updateLcdDisplay(products[i].name + " Removed", "");
          flashLedsBuzzer(LED_REMOVE);
        } else {
          updateLcdDisplay("Item Not In Cart", "");
        }
      }
      validTag = true;
      break;
    }
  }

  if (!validTag) {
    updateLcdDisplay("Not Allowed", "");
    flashLedsBuzzer(LED_REMOVE);
  }

  delay(1000); // Small extra delay for visual comfort
  updateLcdIdleState(); // Revert to totals screen instead of "PLZ ADD ITEM"
}

void handlePhysicalSmsButton() {
  if (digitalRead(SMS_BUTTON_PIN) == LOW) {
    sendSmsToUser();
    delay(1000);
  }
}

void handleSendSms() {
  sendSmsToUser();
  server.sendHeader("Location", "/");
  server.send(303);
}

void sendSmsToUser() {
  String message = "Your Total Bill: Rs " + String(totalBill, 2) + "\n";
  message += "--- Cart Details ---\n";

  for (int i = 0; i < numProducts; i++) {
    if (products[i].quantity > 0) {
      message += products[i].name + ": " + String(products[i].quantity) + " x " + String(products[i].price, 2) + " = Rs " + String(products[i].quantity * products[i].price, 2) + "\n";
    }
  }
  message += "------------------\n";
  message += "Grand Total: Rs " + String(totalBill, 2) + "\n\n";
  message += "UPI Link: upi://pay?pa=8830584864@ybl&pn=Smart%20Shopping%20Cart&mc=1234&tid=00001&tr=1234567890&tn=Payment%20for%20shopping&am=";
  message += String(totalBill, 2);

  gsmSerial.println("AT+CMGF=1");
  delay(100);
  gsmSerial.println("AT+CMGS=\"" + phoneNumber + "\"");
  delay(100);
  gsmSerial.print(message);
  delay(100);
  gsmSerial.write(26);
  delay(2000);

  updateLcdDisplay("SMS Sent!", "");
  delay(1500);
  updateLcdDisplay("!THANKS!", "");
  delay(2000);
  updateLcdIdleState(); // Return to total screen after SMS thank you
}

void updateLcdDisplay(const String& line1, const String& line2) {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(line1);
  lcd.setCursor(0, 1);
  lcd.print(line2);
}

// -------------------------------------------------------------
// LCD IDLE STATE LOGIC (TOTALS / EMPTY CART)
// -------------------------------------------------------------
void updateLcdIdleState() {
  if (totalItems == 0) {
    // If cart is completely empty
    updateLcdDisplay("PLZ ADD ITEM", "TO CART");
  } else {
    // Dynamically print the current totals
    String line1 = "Items: " + String(totalItems);
    String line2 = "Total: Rs " + String(totalBill, 2);
    updateLcdDisplay(line1, line2);
  }
}

void flashLedsBuzzer(int ledPin) {
  digitalWrite(ledPin, HIGH);
  digitalWrite(BUZZER_PIN, HIGH);
  // This 1000ms delay serves as both the hardware flash duration 
  // AND the time the "Added/Removed" message stays on the LCD screen!
  delay(1000); 
  digitalWrite(ledPin, LOW);
  digitalWrite(BUZZER_PIN, LOW);
}

void handleCsvDownload() {
  String csvContent = "Item,Quantity,Unit Price,Total Cost\n";
  for (int i = 0; i < numProducts; i++) {
    if (products[i].quantity > 0) {
      csvContent += products[i].name + "," + String(products[i].quantity) + "," + String(products[i].price, 2) + "," + String(products[i].quantity * products[i].price, 2) + "\n";
    }
  }
  csvContent += "Grand Total," + String(totalItems) + ",," + String(totalBill, 2) + "\n";

  server.sendHeader("Content-Disposition", "attachment; filename=cart_summary.csv");
  server.send(200, "text/csv", csvContent);
}