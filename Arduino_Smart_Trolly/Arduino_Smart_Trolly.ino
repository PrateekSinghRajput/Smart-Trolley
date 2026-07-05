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
#define LED_ADD 33
#define LED_REMOVE 25
#define BUZZER_PIN 26


const char* ssid = "Prateek";
const char* password = "justdoelectronics@#12345";


ESP32WebServer server(80);
MFRC522 mfrc522(SS_PIN, RST_PIN);
LiquidCrystal_I2C lcd(0x27, 16, 2);
SoftwareSerial gsmSerial(RX_PIN, TX_PIN);


String phoneNumber = "+918830584864";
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
  { "A3 DA 9D 39", "Biscuit", "biscuit", 10.00, 0 },
  { "E3 4D DE 39", "Soap", "soap", 20.00, 0 },
  { "73 77 EE 13", "Rice (1KG)", "rice", 30.00, 0 },
  { "C3 83 EA 13", "Tea (50g)", "tea", 40.00, 0 }
};
/*
Scanned Card UID: A3 DA 9D 39
Scanned Card UID: E3 4D DE 39
Scanned Card UID: 73 77 EE 13
Scanned Card UID: C3 83 EA 13

*/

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
  updateLcdDisplay("PLZ ADD ITEM", "TO CART");
  delay(2000);
}

void setupWifi() {
  updateLcdDisplay("Connecting to", "WiFi...");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
  }
  updateLcdDisplay("WiFi Connected", WiFi.localIP().toString());
  Serial.println(WiFi.localIP());
  delay(1000);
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
    return "Failed to obtain time";
  }
  char timeStringBuff[50];
  strftime(timeStringBuff, sizeof(timeStringBuff), "%Y-%m-%d %H:%M:%S", &timeinfo);
  return String(timeStringBuff);
}

void handleRootPage() {
  String page = "<!DOCTYPE html><html><head><title>Smart Shopping Cart</title>";
  page += "<meta name='viewport' content='width=device-width, initial-scale=1'>";
  page += "<style>";
  page += "body{background:#fafafa;margin:0;font-family:Roboto,Arial;text-align:center;}";
  page += ".header{background:#3498db;color:white;padding:20px 0;}";
  page += ".cart-table{width:90%;margin:40px auto;border-collapse:collapse;box-shadow: 0 8px 24px #eee;}";
  page += "th,td{padding:16px;font-size:18px;}";
  page += "th{background:#2d3436;color:#fff;}";
  page += "td,th{border:2px solid #bdc3c7;}";
  page += ".button{font-size:20px;padding:10px 28px;margin:5px 10px;border:none;border-radius:8px;cursor:pointer;transition:0.2s}";
  page += ".inc{background:#27ae60;color:#fff;}";
  page += ".dec{background:#c0392b;color:#fff;}";
  page += ".pay-btn, .sms-btn, .download-btn{font-size:20px;padding:12px 30px;margin:10px;border:none;border-radius:8px;cursor:pointer;transition:0.2s;text-decoration:none;display:inline-block;color:#fff;}";
  page += ".pay-btn{background:#f1c40f;}";
  page += ".sms-btn{background:#3498db;}";
  page += ".download-btn{background:#34495e;}";
  page += ".totals{font-weight:bold;font-size:22px;color:#1abc9c;}";
  page += ".datetime{font-size:16px; color: #bc1a3a; margin-top: 10px;}";
  page += "</style></head><body>";
  page += "<meta http-equiv='refresh' content='2'>";
  page += "<div class='header'><h1>Smart Shopping Cart</h1>";
  page += "<div>IP Address: <b>" + WiFi.localIP().toString() + "</b></div>";
  page += "<div class='datetime'>Current Time: " + getFormattedDateTime() + "</div>";
  page += "</div>";
  page += "<table class='cart-table'><tr>";
  page += "<th>Items</th><th>Qty</th><th>Cost (Rs)</th><th>Action</th></tr>";

  for (int i = 0; i < numProducts; i++) {
    page += "<tr><td>" + products[i].name + "</td><td>" + String(products[i].quantity) + "</td><td>" + String(products[i].quantity * products[i].price, 2) + "</td>";
    page += "<td><button class='button inc' onclick=\"location.href='/increment/" + products[i].urlName + "'\">+</button>";
    page += "<button class='button dec' onclick=\"location.href='/decrement/" + products[i].urlName + "'\">-</button></td></tr>";
  }

  page += "<tr class='totals'><td>Grand Total</td><td>" + String(totalItems) + "</td><td colspan='2'>" + String(totalBill, 2) + "</td></tr></table>";

  // Construct the UPI payment link with the dynamic total bill amount
  String upiLink = "upi://pay?pa=8830584864@ybl&pn=Smart%20Shopping%20Cart&mc=1234&tid=00001&tr=1234567890&tn=Payment%20for%20shopping&am=";
  upiLink += String(totalBill, 2);

  // Three new buttons for UPI, SMS, and CSV
  page += "<a class='pay-btn' href='" + upiLink + "'>Pay Now via UPI</a>";
  page += "<a class='sms-btn' href='/send-sms'>Send Bill SMS</a>";
  page += "<a class='download-btn' href='/download-csv'>Download as CSV</a>";

  page += "</body></html>";
  server.send(200, "text/html", page);
}

void handleItemChange(const String& urlName, int change) {
  for (int i = 0; i < numProducts; i++) {
    if (products[i].urlName == urlName) {
      if (change == 1) {
        products[i].quantity++;
        totalBill += products[i].price;
        totalItems++;
      } else if (change == -1 && products[i].quantity > 0) {
        products[i].quantity--;
        totalBill -= products[i].price;
        totalItems--;
      }
      break;
    }
  }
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

  // --- NEW: Print the Scanned RFID Tag to the Serial Monitor ---
  Serial.print("Scanned Card UID: ");
  Serial.println(content);

  bool validTag = false;
  int actionPinState = digitalRead(ADD_REMOVE_PIN);

  // --- NEW: Print the Pin State to troubleshoot the Add/Remove logic ---
  Serial.print("Pin 14 (ADD_REMOVE) State is: ");
  Serial.println(actionPinState == HIGH ? "HIGH (Adding Item)" : "LOW (Removing Item)");

  for (int i = 0; i < numProducts; i++) {
    if (content == products[i].tagID) {
      
      // If your switch/button makes the pin LOW when you want to ADD, 
      // change 'HIGH' to 'LOW' on the line below!
      if (actionPinState == HIGH) {
        products[i].quantity++;
        totalBill += products[i].price;
        totalItems++;
        updateLcdDisplay(products[i].name + " Added", "Price: " + String(products[i].price, 2));
        flashLedsBuzzer(LED_ADD);
      } else {  // Remove item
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

  // --- NEW: Halt the card to prevent rapid double-scanning ---
  mfrc522.PICC_HaltA();

  delay(2000);
  updateLcdDisplay("PLZ ADD ITEM", "TO CART");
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
}

void updateLcdDisplay(const String& line1, const String& line2) {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(line1);
  lcd.setCursor(0, 1);
  lcd.print(line2);
}

void flashLedsBuzzer(int ledPin) {
  digitalWrite(ledPin, HIGH);
  digitalWrite(BUZZER_PIN, HIGH);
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