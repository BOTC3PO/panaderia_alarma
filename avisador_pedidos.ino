// Avisador de pedidos - panaderia
// Arduino Uno + PN532 (I2C) + LCD 1602 I2C + display 4 digitos 3461BS-1 (anodo comun) + buzzer + boton

#include <Wire.h>
#include <Adafruit_PN532.h>
#include <LiquidCrystal_I2C.h>
#include <SevSeg.h>

const byte PIN_IRQ = 2;
const byte PIN_RESET = A3;   // sin cable, la libreria pide un pin
const byte PIN_BOTON = 7;
const byte PIN_BUZZER = 8;

Adafruit_PN532 nfc(PIN_IRQ, PIN_RESET);
LiquidCrystal_I2C *lcd = nullptr;
SevSeg disp;

// Tarjetas conocidas: cada una recibe un numero de pedido (1, 2, 3...)
const byte MAX_TAGS = 10;
byte tags[MAX_TAGS][7];
byte largos[MAX_TAGS];
byte cantidad = 0;

bool detectando = false;
unsigned long inicioDeteccion = 0;
unsigned long proximaLectura = 0;

bool sonando = false;
unsigned long inicioSonido = 0;

// ---------- LCD ----------
byte buscarLCD() {
  if (hayDispositivo(0x27)) return 0x27;
  if (hayDispositivo(0x3F)) return 0x3F;
  return 0;
}

bool hayDispositivo(byte dir) {
  Wire.beginTransmission(dir);
  return Wire.endTransmission() == 0;
}

void mostrarEspera() {
  lcd->clear();
  lcd->setCursor(0, 0);
  lcd->print("Panaderia");
  lcd->setCursor(0, 1);
  lcd->print("Esperando...");
  disp.blank();
}

// ---------- Pedidos ----------
int numeroDePedido(byte *uid, byte largo) {
  for (byte i = 0; i < cantidad; i++) {
    if (largos[i] == largo && memcmp(tags[i], uid, largo) == 0) return i + 1;
  }
  if (cantidad >= MAX_TAGS) return 0;
  memcpy(tags[cantidad], uid, largo);
  largos[cantidad] = largo;
  cantidad++;
  return cantidad;
}

void avisar(int pedido) {
  lcd->clear();
  lcd->setCursor(0, 0);
  lcd->print("Pedido listo!");
  lcd->setCursor(0, 1);
  lcd->print("Numero: ");
  lcd->print(pedido);
  disp.setNumber(pedido);
  sonando = true;
  inicioSonido = millis();
}

// Ding-dong de dos notas (buzzer pasivo), sin bloquear el programa
byte pasoSonido = 0;

void actualizarBuzzer() {
  if (!sonando) {
    pasoSonido = 0;
    return;
  }
  unsigned long t = millis() - inicioSonido;

  if (t < 300) {
    if (pasoSonido == 0) { tone(PIN_BUZZER, 1319); pasoSonido = 1; }   // ding
  } else if (t < 800) {
    if (pasoSonido == 1) { tone(PIN_BUZZER, 988); pasoSonido = 2; }    // dong
  } else {
    noTone(PIN_BUZZER);
    sonando = false;
  }
}

// ---------- NFC ----------
void leerTarjeta() {
  unsigned long ahora = millis();

  if (!detectando) {
    if (ahora < proximaLectura) return;
    nfc.startPassiveTargetIDDetection(PN532_MIFARE_ISO14443A);
    detectando = true;
    inicioDeteccion = ahora;
  } else if (digitalRead(PIN_IRQ) == LOW) {
    uint8_t uid[7];
    uint8_t largo = 0;
    detectando = false;
    if (nfc.readDetectedPassiveTargetID(uid, &largo)) {
      Serial.print("Tarjeta UID:");
      for (byte i = 0; i < largo; i++) {
        Serial.print(' ');
        Serial.print(uid[i], HEX);
      }
      Serial.println();
      int pedido = numeroDePedido(uid, largo);
      if (pedido > 0) avisar(pedido);
      proximaLectura = ahora + 1500;   // evita leer la misma tarjeta dos veces
    } else {
      proximaLectura = ahora + 100;    // no habia tarjeta, buscar de nuevo
    }
  } else if (ahora - inicioDeteccion > 2000) {
    // Si el lector no responde, reiniciamos la deteccion
    detectando = false;
    proximaLectura = ahora + 50;
  }
}

// ---------- Boton ----------
void revisarBoton() {
  if (digitalRead(PIN_BOTON) != LOW) return;
  delay(20);                                   // anti rebote
  if (digitalRead(PIN_BOTON) != LOW) return;
  Serial.println("Boton");
  sonando = false;
  noTone(PIN_BUZZER);
  mostrarEspera();
  while (digitalRead(PIN_BOTON) == LOW) disp.refreshDisplay();
  delay(30);
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BOTON, INPUT_PULLUP);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);

  // Display 3461BS-1 (anodo comun), 1k en cada segmento
  byte digitos[] = {9, 10, 11, 12};
  byte segmentos[] = {3, 4, 5, 6, 13, A0, A1, A2};
  disp.begin(COMMON_ANODE, 4, digitos, segmentos, true);
  disp.blank();

  Wire.begin();
  byte dirLCD = buscarLCD();
  if (dirLCD == 0) {
    Serial.println("No se encontro el LCD: revisar SDA, SCL, VCC y GND");
    dirLCD = 0x27;
  }
  Serial.print("LCD en 0x");
  Serial.println(dirLCD, HEX);
  lcd = new LiquidCrystal_I2C(dirLCD, 16, 2);
  lcd->init();
  lcd->backlight();

  nfc.begin();
  if (!nfc.getFirmwareVersion()) {
    lcd->print("Error PN532");
    Serial.println("No se encontro el PN532: revisar cables y llaves");
    while (true) {}
  }
  nfc.SAMConfig();
  nfc.setPassiveActivationRetries(0x10);   // cada busqueda termina sola si no hay tarjeta
  Serial.println("PN532 listo");
  mostrarEspera();
}

void loop() {
  disp.refreshDisplay();
  leerTarjeta();
  actualizarBuzzer();
  revisarBoton();
}