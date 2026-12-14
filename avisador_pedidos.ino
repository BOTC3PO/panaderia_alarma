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



unsigned long proximaLectura = 0;

bool sonando = false;
unsigned long inicioSonido = 0;

// ---------- Melodias ----------
// Se guardan en la memoria de programa (PROGMEM) para no gastar RAM.
// Frecuencia 0 = silencio. Duraciones en milisegundos.

// 1) Marcha de El Cascanueces (Tchaikovsky)
const int M1_NOTAS[] PROGMEM = {587,   0, 587,  0, 587,  0, 587,  0, 659,   0, 659,   0, 740,   0, 587,   0, 659};
const int M1_DUR[] PROGMEM =   {210, 220, 100, 40, 100, 50, 100, 40, 210, 220, 210, 220, 210, 220, 210, 220, 860};

// 2) Fur Elise (Beethoven)
const int M2_NOTAS[] PROGMEM = {659, 622, 659, 622, 659, 494, 587, 523, 440};
const int M2_DUR[] PROGMEM =   {170, 170, 170, 170, 170, 170, 170, 170, 500};

// 3) Oda a la alegria (Beethoven)
const int M3_NOTAS[] PROGMEM = {659, 659, 698, 784, 784, 698, 659, 587, 523, 523, 587, 659, 659, 587, 587};
const int M3_DUR[] PROGMEM =   {250, 250, 250, 250, 250, 250, 250, 250, 250, 250, 250, 250, 375, 125, 500};

// 4) Quinta sinfonia (Beethoven)
const int M4_NOTAS[] PROGMEM = {784, 784, 784, 622, 0, 698, 698, 698, 587};
const int M4_DUR[] PROGMEM =   {150, 150, 150, 700, 250, 150, 150, 150, 900};

struct Melodia {
  const int *notas;
  const int *dur;
  byte cant;
};

const Melodia MELODIAS[] = {
  {M1_NOTAS, M1_DUR, sizeof(M1_NOTAS) / sizeof(int)},
  {M2_NOTAS, M2_DUR, sizeof(M2_NOTAS) / sizeof(int)},
  {M3_NOTAS, M3_DUR, sizeof(M3_NOTAS) / sizeof(int)},
  {M4_NOTAS, M4_DUR, sizeof(M4_NOTAS) / sizeof(int)}
};
const byte CANT_MELODIAS = sizeof(MELODIAS) / sizeof(MELODIAS[0]);

byte melodiaActual = 0;
byte notaActual = 255;

void actualizarBuzzer() {
  if (!sonando) {
    notaActual = 255;
    return;
  }
  const Melodia &m = MELODIAS[melodiaActual];
  unsigned long t = millis() - inicioSonido;
  unsigned long acum = 0;
  for (byte i = 0; i < m.cant; i++) {
    int dur = pgm_read_word(&m.dur[i]);
    acum += dur;
    if (t < acum) {
      if (notaActual != i) {
        notaActual = i;
        int nota = pgm_read_word(&m.notas[i]);
        if (nota == 0) noTone(PIN_BUZZER);
        else tone(PIN_BUZZER, nota, dur - 20);   // 20 ms de silencio al final
      }
      return;
    }
  }
  noTone(PIN_BUZZER);
  sonando = false;
  notaActual = 255;
}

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
// Lee el bloque 4: "PAN" + número de pedido (4 bytes). Devuelve 0 si no es una tarjeta de la app.
int leerPedido(uint8_t *uid, uint8_t largo) {
  if (largo != 4) return 0;                       // Mifare Classic tiene UID de 4 bytes
  uint8_t clave[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  if (!nfc.mifareclassic_AuthenticateBlock(uid, largo, 4, 0, clave)) return 0;

  uint8_t d[16];
  if (!nfc.mifareclassic_ReadDataBlock(4, d)) return 0;
  if (d[0] != 'P' || d[1] != 'A' || d[2] != 'N') return 0;

  long n = ((long)d[3] << 24) | ((long)d[4] << 16) | ((long)d[5] << 8) | d[6];
  if (n < 1 || n > 9999) return 0;
  return (int)n;
}
void avisarDesconocida() {
  lcd->clear();
  lcd->setCursor(0, 0);
  lcd->print("Tarjeta");
  lcd->setCursor(0, 1);
  lcd->print("desconocida");
  disp.blank();
}

void avisar(int pedido) {
  lcd->clear();
  lcd->setCursor(0, 0);
  lcd->print("Pedido listo!");
  lcd->setCursor(0, 1);
  lcd->print("Numero: ");
  lcd->print(pedido);
  disp.setNumber(pedido);
  melodiaActual = random(CANT_MELODIAS);
  notaActual = 255;
  sonando = true;
  inicioSonido = millis();
}

// ---------- NFC ----------
unsigned long ultimoChequeo = 0;

void iniciarNFC() {
  nfc.begin();
  nfc.SAMConfig();
}

void leerTarjeta() {
  unsigned long ahora = millis();
  if (ahora < proximaLectura) return;

  // Cada 5 s verificamos que el lector conteste; si no, lo reiniciamos
  if (ahora - ultimoChequeo > 5000) {
    ultimoChequeo = ahora;
    if (!nfc.getFirmwareVersion()) {
      Serial.println("PN532 no responde, reiniciando");
      iniciarNFC();
    }
  }

  uint8_t uid[7];
  uint8_t largo = 0;
  // Espera maxima 30 ms por tarjeta (el display se apaga ese rato)
  if (nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &largo, 30)) {
    Serial.print("Tarjeta UID: {");
    for (byte i = 0; i < largo; i++) {
      Serial.print("0x");
      if (uid[i] < 0x10) Serial.print('0');
      Serial.print(uid[i], HEX);
      if (i < largo - 1) Serial.print(", ");
    }
    Serial.println("}");
    int pedido = leerPedido(uid, largo);
    if (pedido > 0) avisar(pedido);
    else avisarDesconocida();
    proximaLectura = ahora + 1500;   // evita leer la misma tarjeta dos veces
  } else {
    proximaLectura = ahora + 120;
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
  randomSeed(analogRead(A3));   // A3 sin cable: ruido aleatorio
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
  ultimoChequeo = millis();
  Serial.println("PN532 listo");
  mostrarEspera();
}

void loop() {
  disp.refreshDisplay();
  leerTarjeta();
  actualizarBuzzer();
  revisarBoton();
}
