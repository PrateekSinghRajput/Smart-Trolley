/*
 * SMART TROLLEY SYSTEM - FINAL VERSION
 * Features: RFID Scanning, LCD Display, Active Buzzer, SMS Checkout, Item Removal
 */

#include <SPI.h>
#include <MFRC522.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <SoftwareSerial.h> 

// --- PIN DEFINITIONS ---
#define SS_PIN 10
#define RST_PIN 9
#define CHECKOUT_BUTTON_PIN 7
#define REMOVE_BUTTON_PIN 6    // <-- New Remove Button Pin
#define BUZZER_PIN 5   

// GSM Pins: Arduino Pin 3 MUST connect to GSM TX. Arduino Pin 2 MUST connect to GSM RX.
#define GSM_RX_PIN 3
#define GSM_TX_PIN 2

// --- INITIALIZE MODULES ---
MFRC522 rfid(SS_PIN, RST_PIN);
LiquidCrystal_I2C lcd(0x27, 16, 2); 
SoftwareSerial gsm(GSM_RX_PIN, GSM_TX_PIN); 

// --- ITEM DATABASE STRUCTURE ---
struct Item {
  String uid;
  String name;
  float price;
};

// Your product database
Item database[] = {
  {"E34DDE39", "Milk", 55.00},
  {"C3230207", "Bread", 40.00},
  {"C36E9213", "Coffee", 150.00},
  {"13DFE613", "Sugar", 45.00} 
};

const int databaseSize = sizeof(database) / sizeof(database[0]);

// --- SHOPPING CART VARIABLES ---
#define MAX_ITEMS 15          
Item cart[MAX_ITEMS];         
float totalCost = 0.0;
int itemCount = 0;

void setup() {
  Serial.begin(9600);
  gsm.begin(9600);      
  SPI.begin();          
  rfid.PCD_Init();      
  
  pinMode(CHECKOUT_BUTTON_PIN, INPUT_PULLUP); 
  pinMode(REMOVE_BUTTON_PIN, INPUT_PULLUP);   // Initialize Remove Button
  pinMode(BUZZER_PIN, OUTPUT);        
  digitalWrite(BUZZER_PIN, LOW);      
  
  lcd.init();           
  lcd.backlight();      
  
  // Welcome Message
  lcd.setCursor(0, 0);
  lcd.print(" Smart Trolley ");
  lcd.setCursor(0, 1);
  lcd.print(" System Ready! ");
  
  // Start-up Beep
  digitalWrite(BUZZER_PIN, HIGH);
  delay(200);
  digitalWrite(BUZZER_PIN, LOW);
  delay(1800);
  
  updateMainScreen();   
}

void loop() {
  // 1. Check if the checkout button is pressed
  if (digitalRead(CHECKOUT_BUTTON_PIN) == LOW) {
    delay(50); // Debounce delay
    if (digitalRead(CHECKOUT_BUTTON_PIN) == LOW) {
      if (itemCount > 0) {
        sendSMS();
      } else {
        lcd.clear();
        lcd.setCursor(0, 0);
        lcd.print("Cart is Empty!");
        delay(2000);
        updateMainScreen();
      }
      while (digitalRead(CHECKOUT_BUTTON_PIN) == LOW); // Wait for button release
    }
  }

  // 2. Look for new RFID cards
  if (!rfid.PICC_IsNewCardPresent()) return;
  if (!rfid.PICC_ReadCardSerial()) return;

  // 3. Process the UID
  String scannedUID = "";
  for (byte i = 0; i < rfid.uid.size; i++) {
    scannedUID += String(rfid.uid.uidByte[i] < 0x10 ? "0" : "");
    scannedUID += String(rfid.uid.uidByte[i], HEX);
  }
  scannedUID.toUpperCase();
  
  Serial.print("Scanned UID: ");
  Serial.println(scannedUID);

  // --- DATABASE LOOKUP ---
  bool itemFound = false;
  
  for (int i = 0; i < databaseSize; i++) {
    if (scannedUID == database[i].uid) {
      itemFound = true;
      
      // Check if the Remove Button is being held down during the scan
      if (digitalRead(REMOVE_BUTTON_PIN) == LOW) {
        removeItem(database[i]); // Call remove function
      } else {
        processItem(database[i]); // Call normal add function
      }
      break; 
    }
  }

  // Handle unknown tags 
  if (!itemFound) {
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Not Valid Card!");
    
    // Long error beep for invalid cards
    digitalWrite(BUZZER_PIN, HIGH);
    delay(500);
    digitalWrite(BUZZER_PIN, LOW);
    
    delay(1000); 
    updateMainScreen();
  }

  rfid.PICC_HaltA(); 
}

// Function to handle adding an item to the cart array
void processItem(Item newItem) {
  if (itemCount >= MAX_ITEMS) {
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Cart is Full!");
    
    // 3 quick beeps for full cart error
    for(int i=0; i<3; i++) {
      digitalWrite(BUZZER_PIN, HIGH); delay(100);
      digitalWrite(BUZZER_PIN, LOW); delay(100);
    }
    
    delay(1500);
    updateMainScreen();
    return;
  }
  
  // Single beep for success add
  digitalWrite(BUZZER_PIN, HIGH);
  delay(100);
  digitalWrite(BUZZER_PIN, LOW);
  
  cart[itemCount] = newItem; 
  itemCount++;
  totalCost += newItem.price;

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Added: " + newItem.name);
  lcd.setCursor(0, 1);
  lcd.print("Cost: Rs." + String(newItem.price));
  
  delay(2000); 
  updateMainScreen(); 
}

// Function to handle removing an item from the cart array
void removeItem(Item itemToRemove) {
  bool foundInCart = false;
  int foundIndex = -1;

  // Search the current cart array for the item
  for (int i = 0; i < itemCount; i++) {
    if (cart[i].uid == itemToRemove.uid) {
      foundInCart = true;
      foundIndex = i;
      break; // Stop searching once we find the first instance of it
    }
  }

  if (foundInCart) {
    // Deduct the price
    totalCost -= itemToRemove.price;
    // Prevent floating point errors causing negative zero (e.g., -0.01)
    if (totalCost < 0) totalCost = 0.0; 

    // Shift the remaining items in the array down to fill the gap
    for (int i = foundIndex; i < itemCount - 1; i++) {
      cart[i] = cart[i + 1];
    }
    itemCount--; // Reduce the total item count

    // Double beep for successful removal
    digitalWrite(BUZZER_PIN, HIGH); delay(100);
    digitalWrite(BUZZER_PIN, LOW); delay(100);
    digitalWrite(BUZZER_PIN, HIGH); delay(100);
    digitalWrite(BUZZER_PIN, LOW);

    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Removed: " + itemToRemove.name);
    lcd.setCursor(0, 1);
    lcd.print("- Rs." + String(itemToRemove.price));
    
    delay(2000);
  } else {
    // Item was scanned for removal but isn't actually in the cart
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Not in Cart!");
    
    // Error beep
    digitalWrite(BUZZER_PIN, HIGH); delay(500);
    digitalWrite(BUZZER_PIN, LOW);
    delay(1500);
  }
  
  updateMainScreen();
}

// Function to send the SMS Receipt (Includes Serial Debugging)
void sendSMS() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Sending SMS...");
  lcd.setCursor(0, 1);
  lcd.print("Please Wait...");
  
  Serial.println("\n--- STARTING SMS PROCESS ---");

  gsm.println("AT"); 
  delay(1000);
  printGSMResponse();

  gsm.println("AT+CMGF=1"); 
  delay(1000);
  printGSMResponse();
  
  gsm.println("AT+CMGS=\"+919975617490\""); 
  delay(1000); 
  printGSMResponse();
  
  gsm.print("Smart Trolley Receipt:\n");
  for (int i = 0; i < itemCount; i++) {
    gsm.print(cart[i].name);
    gsm.print(" - Rs.");
    gsm.print(cart[i].price);
    gsm.print("\n");
  }
  gsm.print("--------\n");
  gsm.print("Total: Rs.");
  gsm.print(totalCost);
  
  delay(500);
  gsm.write(26); 
  Serial.println("\nPayload sent to module, waiting for network transmission...");
  
  delay(5000); 
  printGSMResponse();
  
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("SMS Processed!");
  lcd.setCursor(0, 1);
  lcd.print("Thank You!");
  
  digitalWrite(BUZZER_PIN, HIGH);
  delay(800);
  digitalWrite(BUZZER_PIN, LOW);
  
  delay(2000);

  // --- AUTO RESET CART FOR NEXT CUSTOMER ---
  itemCount = 0;
  totalCost = 0.0;
  
  updateMainScreen();
}

// Helper function to read GSM UART buffer and print to Serial Monitor
void printGSMResponse() {
  while(gsm.available()) {
    Serial.write(gsm.read());
  }
}

// Function to update the default screen
void updateMainScreen() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Items: " + String(itemCount));
  lcd.setCursor(0, 1);
  lcd.print("Total: Rs." + String(totalCost));
}