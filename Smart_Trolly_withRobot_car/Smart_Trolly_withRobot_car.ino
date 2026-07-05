#include <SPI.h>
#include <MFRC522.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LiquidCrystal_I2C.h>
#include <Wire.h>

// RFID Pins
#define SS_PIN 15  
#define RST_PIN 2  

// Ultrasonic Pins
#define TRIG_PIN 17
#define ECHO_PIN 5

// Motor control pins (direction only)
#define IN1 14
#define IN2 27
#define IN3 26
#define IN4 25

// Buzzer and button pin
int buzzer = 32;
int buttonPin = 12;  // Used for add/remove item

// Cart variables
int p1 = 0, p2 = 0, p3 = 0, p4 = 0;
int c1 = 0, c2 = 0, c3 = 0, c4 = 0;
double total = 0;
int count_prod = 0;

// Timer for Serial Monitor (prevents flooding)
unsigned long lastSerialPrint = 0;

MFRC522 mfrc522(SS_PIN, RST_PIN);
WebServer server(80);
LiquidCrystal_I2C lcd(0x27, 16, 2);

const char* ssid = "Prateek";
const char* password = "justdoelectronics@#12345";

// ==========================================
// MODERN HTML DASHBOARD (Stored in PROGMEM)
// ==========================================
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang='en'>
<head>
  <meta charset='UTF-8'>
  <meta name='viewport' content='width=device-width, initial-scale=1.0'>
  <title>Smart Cart Dashboard</title>
  <link href="https://fonts.googleapis.com/css2?family=Poppins:wght@300;400;600&display=swap" rel="stylesheet">
  <style>
    body { font-family: 'Poppins', sans-serif; background-color: #f4f7f6; margin: 0; padding: 0; color: #333; }
    header { background: #2c3e50; color: white; text-align: center; padding: 20px 0; box-shadow: 0 4px 6px rgba(0,0,0,0.1); }
    header h1 { margin: 0; font-size: 24px; }
    .container { max-width: 900px; margin: 30px auto; padding: 0 20px; }
    .grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(200px, 1fr)); gap: 20px; }
    .card { background: white; padding: 20px; border-radius: 12px; box-shadow: 0 4px 8px rgba(0,0,0,0.05); text-align: center; transition: transform 0.2s; }
    .card:hover { transform: translateY(-5px); }
    .emoji { font-size: 40px; margin-bottom: 10px; }
    .card h3 { margin: 10px 0; font-size: 18px; color: #2c3e50; }
    .price { color: #7f8c8d; font-size: 14px; margin-bottom: 15px; }
    .controls { display: flex; justify-content: center; align-items: center; gap: 15px; margin-bottom: 15px; }
    .btn { border: none; border-radius: 5px; width: 35px; height: 35px; font-size: 20px; font-weight: bold; color: white; cursor: pointer; transition: 0.2s; }
    .btn-minus { background-color: #e74c3c; }
    .btn-minus:hover { background-color: #c0392b; }
    .btn-plus { background-color: #2ecc71; }
    .btn-plus:hover { background-color: #27ae60; }
    .qty { font-size: 18px; font-weight: 600; width: 20px; }
    .subtotal { font-weight: 600; color: #2980b9; }
    .summary { margin-top: 30px; background: white; padding: 20px; border-radius: 12px; box-shadow: 0 4px 8px rgba(0,0,0,0.05); display: flex; justify-content: space-between; align-items: center; }
    .summary-text h2 { margin: 0; font-size: 20px; }
    .pay-btn { background: #3498db; color: white; border: none; padding: 15px 30px; font-size: 18px; font-weight: 600; border-radius: 8px; cursor: pointer; transition: 0.3s; }
    .pay-btn:hover { background: #2980b9; }
  </style>
</head>
<body>
  <header>
    <h1>🛒 Smart Shopping Cart</h1>
  </header>
  <div class="container">
    <div class="grid">
      <div class="card">
        <div class="emoji">🍪</div>
        <h3>Biscuit</h3>
        <div class="price">₹10 / unit</div>
        <div class="controls">
          <button class="btn btn-minus" onclick="updateItem(1, 'remove')">-</button>
          <span class="qty" id="p1">0</span>
          <button class="btn btn-plus" onclick="updateItem(1, 'add')">+</button>
        </div>
        <div class="subtotal">Total: ₹<span id="c1">0</span></div>
      </div>
      <div class="card">
        <div class="emoji">🧼</div>
        <h3>Soap</h3>
        <div class="price">₹20 / unit</div>
        <div class="controls">
          <button class="btn btn-minus" onclick="updateItem(2, 'remove')">-</button>
          <span class="qty" id="p2">0</span>
          <button class="btn btn-plus" onclick="updateItem(2, 'add')">+</button>
        </div>
        <div class="subtotal">Total: ₹<span id="c2">0</span></div>
      </div>
      <div class="card">
        <div class="emoji">🍚</div>
        <h3>Rice (1kg)</h3>
        <div class="price">₹30 / unit</div>
        <div class="controls">
          <button class="btn btn-minus" onclick="updateItem(3, 'remove')">-</button>
          <span class="qty" id="p3">0</span>
          <button class="btn btn-plus" onclick="updateItem(3, 'add')">+</button>
        </div>
        <div class="subtotal">Total: ₹<span id="c3">0</span></div>
      </div>
      <div class="card">
        <div class="emoji">☕</div>
        <h3>Tea (50g)</h3>
        <div class="price">₹40 / unit</div>
        <div class="controls">
          <button class="btn btn-minus" onclick="updateItem(4, 'remove')">-</button>
          <span class="qty" id="p4">0</span>
          <button class="btn btn-plus" onclick="updateItem(4, 'add')">+</button>
        </div>
        <div class="subtotal">Total: ₹<span id="c4">0</span></div>
      </div>
    </div>
    
    <div class="summary">
      <div class="summary-text">
        <h2>Total Items: <span id="count">0</span></h2>
        <h2>Grand Total: ₹<span id="total">0</span></h2>
      </div>
      <button class="pay-btn" onclick="alert('Redirecting to payment gateway...')">Pay Now</button>
    </div>
  </div>

  <script>
    // Fetch latest data from ESP32
    async function fetchCart() {
      try {
        const response = await fetch('/data');
        const data = await response.json();
        document.getElementById('p1').innerText = data.p1; document.getElementById('c1').innerText = data.c1;
        document.getElementById('p2').innerText = data.p2; document.getElementById('c2').innerText = data.c2;
        document.getElementById('p3').innerText = data.p3; document.getElementById('c3').innerText = data.c3;
        document.getElementById('p4').innerText = data.p4; document.getElementById('c4').innerText = data.c4;
        document.getElementById('count').innerText = data.count;
        document.getElementById('total').innerText = data.total;
      } catch (error) { console.error('Error fetching data'); }
    }

    // Send Add/Remove action to ESP32
    async function updateItem(item, action) {
      try {
        await fetch(`/update?item=${item}&action=${action}`);
        fetchCart(); // Instantly refresh UI after updating
      } catch (error) { console.error('Error updating item'); }
    }

    // Auto-refresh data every 2 seconds (updates UI if physical RFID is used)
    setInterval(fetchCart, 2000);
    window.onload = fetchCart;
  </script>
</body>
</html>
)rawliteral";

// ==========================================
// SETUP FUNCTION
// ==========================================
void setup() {
  Serial.begin(115200);
  SPI.begin();
  mfrc522.PCD_Init();

  lcd.init();
  lcd.backlight();

  pinMode(buzzer, OUTPUT);
  pinMode(buttonPin, INPUT_PULLUP);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  // Motor pins
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);

  Serial.println("Connecting to WiFi...");
  WiFi.begin(ssid, password);
  lcd.setCursor(0,0);
  lcd.print("Connecting Wifi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    lcd.setCursor(0,1);
    lcd.print("Connecting...");
    Serial.print(".");
  }
  
  Serial.println("\nWiFi Connected!");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());
  
  lcd.clear();
  lcd.print("WiFi Connected");
  lcd.setCursor(0,1);
  lcd.print(WiFi.localIP());
  delay(2000);
  lcd.clear();

  // Route: Serve main dashboard page
  server.on("/", []() {
    server.send(200, "text/html", index_html);
  });

  // Route: Send JSON data to dashboard
  server.on("/data", []() {
    String json = "{";
    json += "\"p1\":" + String(p1) + ",\"c1\":" + String(c1) + ",";
    json += "\"p2\":" + String(p2) + ",\"c2\":" + String(c2) + ",";
    json += "\"p3\":" + String(p3) + ",\"c3\":" + String(c3) + ",";
    json += "\"p4\":" + String(p4) + ",\"c4\":" + String(c4) + ",";
    json += "\"count\":" + String(count_prod) + ",";
    json += "\"total\":" + String(total);
    json += "}";
    server.send(200, "application/json", json);
  });

  // Route: Handle add/remove requests from the web dashboard
  server.on("/update", []() {
    if (server.hasArg("item") && server.hasArg("action")) {
      int item = server.arg("item").toInt();
      String action = server.arg("action");

      int price = (item == 1) ? 10 : (item == 2) ? 20 : (item == 3) ? 30 : 40;
      bool success = false;
      String itemName = (item == 1) ? "Biscuit" : (item == 2) ? "Soap" : (item == 3) ? "Rice" : "Tea";

      if (action == "add") {
        if (item == 1) p1++; else if (item == 2) p2++; else if (item == 3) p3++; else if (item == 4) p4++;
        total += price; count_prod++; success = true;
      } 
      else if (action == "remove") {
        if (item == 1 && p1 > 0) { p1--; success = true; }
        else if (item == 2 && p2 > 0) { p2--; success = true; }
        else if (item == 3 && p3 > 0) { p3--; success = true; }
        else if (item == 4 && p4 > 0) { p4--; success = true; }
        
        if (success) { total -= price; count_prod--; }
      }
      
      // Update totals
      c1 = p1 * 10; c2 = p2 * 20; c3 = p3 * 30; c4 = p4 * 40;

      // Beep & Update physical LCD when Web Button is clicked
      if(success) {
        lcd.clear();
        lcd.setCursor(0,0);
        lcd.print(action == "add" ? "Web: Added" : "Web: Removed");
        lcd.setCursor(0,1);
        lcd.print(itemName);
        digitalWrite(buzzer, HIGH); 
        delay(150); // Short beep so web request doesn't timeout
        digitalWrite(buzzer, LOW);
      }

      server.send(200, "text/plain", "OK");
    } else {
      server.send(400, "text/plain", "Bad Request");
    }
  });

  server.begin();

  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("WELCOME");
  Serial.println("System Initialized. WELCOME.");
  delay(2000);
  
  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("PLZ ADD ITEM");
  lcd.setCursor(0,1);
  lcd.print("TO CART");
  delay(2000);
  lcd.clear();
}

// Ultrasonic distance function
long readUltrasonic() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  long duration = pulseIn(ECHO_PIN, HIGH, 30000);
  long distanceCm = duration * 0.034 / 2;
  return distanceCm;
}

// Move forward (both motors forward)
void moveForward() {
  digitalWrite(IN1, HIGH);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, HIGH);
  digitalWrite(IN4, LOW);
}

// Stop motors
void stopMotors() {
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, LOW);
}

// ==========================================
// MAIN LOOP
// ==========================================
void loop() {
  server.handleClient(); // Listen for web requests

  long distance = readUltrasonic();
  int buttonState = digitalRead(buttonPin);

  // Print Continuous Sensor Data every 1 second
  if (millis() - lastSerialPrint > 1000) {
    Serial.print("Distance: ");
    Serial.print(distance);
    Serial.print(" cm | Button State: ");
    Serial.println(buttonState == 1 ? "1 (Add Mode)" : "0 (Remove Mode)");
    lastSerialPrint = millis();
  }

  // Motor Logic based on distance
  if (distance > 20 && distance < 40) {
    moveForward();
  } else if (distance > 5 && distance < 10) {
    stopMotors();
  } else if (distance > 40 && distance < 200) {
    stopMotors();
  }

  // Check for RFID Card
  if (!mfrc522.PICC_IsNewCardPresent()) return;
  if (!mfrc522.PICC_ReadCardSerial()) return;

  // Read RFID Tag
  String content = "";
  for (byte i = 0; i < mfrc522.uid.size; i++) {
    content += String(mfrc522.uid.uidByte[i] < 0x10 ? " 0" : " ");
    content += String(mfrc522.uid.uidByte[i], HEX);
  }
  content.toUpperCase();
  
  String tagID = content.substring(1);
  
  Serial.print(">>> RFID Tag Scanned: ");
  Serial.println(tagID);

  // RFID Item Logic
  if ((tagID == "B7 CF 8F 5F") && buttonState == 1) {
    p1++; total += 10; count_prod++;
    lcd.clear(); lcd.print("Biscuit Added"); lcd.setCursor(0,1); lcd.print("Price: 10");
    digitalWrite(buzzer, HIGH); delay(2000); digitalWrite(buzzer, LOW);
  } 
  else if ((tagID == "B7 CF 8F 5F") && buttonState == 0 && p1 > 0) {
    p1--; total -= 10; count_prod--;
    lcd.clear(); lcd.print("Biscuit Removed");
    digitalWrite(buzzer, HIGH); delay(2000); digitalWrite(buzzer, LOW);
  }
  else if ((tagID == "F7 B9 80 5F") && buttonState == 1) {
    p2++; total += 20; count_prod++;
    lcd.clear(); lcd.print("Soap Added"); lcd.setCursor(0,1); lcd.print("Price: 20");
    digitalWrite(buzzer, HIGH); delay(2000); digitalWrite(buzzer, LOW);
  } 
  else if ((tagID == "F7 B9 80 5F") && buttonState == 0 && p2 > 0) {
    p2--; total -= 20; count_prod--;
    lcd.clear(); lcd.print("Soap Removed");
    digitalWrite(buzzer, HIGH); delay(2000); digitalWrite(buzzer, LOW);
  }
  else if ((tagID == "57 B2 6E 5F") && buttonState == 1) {
    p3++; total += 30; count_prod++;
    lcd.clear(); lcd.print("Rice Added"); lcd.setCursor(0,1); lcd.print("Price: 30");
    digitalWrite(buzzer, HIGH); delay(2000); digitalWrite(buzzer, LOW);
  } 
  else if ((tagID == "57 B2 6E 5F") && buttonState == 0 && p3 > 0) {
    p3--; total -= 30; count_prod--;
    lcd.clear(); lcd.print("Rice Removed");
    digitalWrite(buzzer, HIGH); delay(2000); digitalWrite(buzzer, LOW);
  }
  else if ((tagID == "47 C2 6E 5F") && buttonState == 1) {
    p4++; total += 40; count_prod++;
    lcd.clear(); lcd.print("Tea Added"); lcd.setCursor(0,1); lcd.print("Price: 40");
    digitalWrite(buzzer, HIGH); delay(2000); digitalWrite(buzzer, LOW);
  } 
  else if ((tagID == "47 C2 6E 5F") && buttonState == 0 && p4 > 0) {
    p4--; total -= 40; count_prod--;
    lcd.clear(); lcd.print("Tea Removed");
    digitalWrite(buzzer, HIGH); delay(2000); digitalWrite(buzzer, LOW);
  }

  // Update cost variables for backend syncing
  c1 = p1 * 10;
  c2 = p2 * 20;
  c3 = p3 * 30;
  c4 = p4 * 40;
}