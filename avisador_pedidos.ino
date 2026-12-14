#include <Wire.h>
#include <Adafruit_PN532.h>
#include <LiquidCrystal_I2C.h>
#include <SevSeg.h>

const byte PIN_IRQ = 2;
const byte PIN_RESET = A3;   // no se conecta, la libreria pide un pin
const byte PIN_BOTON = 7;
const byte PIN_BUZZER = 8;

Adafruit_PN532 nfc(PIN_IRQ, PIN_RESET);
LiquidCrystal_I2C lcd(0x27, 16, 2);   // si el LCD no muestra nada, probar 0x3F
SevSeg disp;

// Cada tarjeta nueva recibe el siguiente numero de pedido (1, 2, 3...)
const byte MAX_TAGS = 10;
byte tags[MAX_TAGS][7];
byte largos[MAX_TAGS];
byte cantidad = 0;

bool leyendo = false;            // el PN532 esta esperando una tarjeta
unsigned long proximaLectura = 0;
bool sonando = false;
unsigned long inicioSonido = 0;

void mostrarEspera() {
  lcd.clear();
  lcd.print("Panaderia");
  lcd.setCursor(0, 1);
  lcd.print("Esperando...");
  disp.blank();
}

// Devuelve el numero de pedido de la tarjeta, o 0 si no hay lugar
int numeroDePedido(byte *uid, byte largo) {
  for (byte i = 0; i < cantidad; i++) {
    if (largos[i] == largo && memcmp(tags[i], uid, largo) == 0) return i + 1;
  }
  if (cantidad == MAX_TAGS) return 0;
  memcpy(tags[cantidad], uid, largo);
  largos[cantidad] = largo;
  cantidad++;
  return cantidad;
}

void avisar(int pedido) {
  lcd.clear();
  lcd.print("Pedido listo!");
  lcd.setCursor(0, 1);
  lcd.print("Numero: ");
  lcd.print(pedido);
  disp.setNumber(pedido);
  sonando = true;
  inicioSonido = millis();
}

// Dos beeps sin usar delay()
void actualizarBuzzer() {
  if (!sonando) return;
  unsigned long t = millis() - inicioSonido;
  bool encendido = (t < 200) || (t >= 350 && t < 550);
  digitalWrite(PIN_BUZZER, encendido ? HIGH : LOW);
  if (t >= 550) sonando = false;
}

void leerTarjeta() {
  if (!leyendo) {
    if (millis() < proximaLectura) return;
    nfc.startPassiveTargetIDDetection(PN532_MIFARE_ISO14443A);
    leyendo = true;
    return;
  }

  if (digitalRead(PIN_IRQ) == HIGH) return;   // todavia no hay tarjeta

  byte uid[7];
  byte largo = 0;
  if (nfc.readDetectedPassiveTargetID(uid, &largo) && largo <= 7) {
    int pedido = numeroDePedido(uid, largo);
    if (pedido > 0) avisar(pedido);
  }
  leyendo = false;
  proximaLectura = millis() + 1500;   // evita leer dos veces la misma tarjeta
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BOTON, INPUT_PULLUP);
  pinMode(PIN_BUZZER, OUTPUT);

  // Display 3461BS-1 (anodo comun), 1k en cada segmento
  byte digitos[] = {9, 10, 11, 12};
  byte segmentos[] = {3, 4, 5, 6, 13, A0, A1, A2};
  disp.begin(COMMON_ANODE, 4, digitos, segmentos, true);
  disp.blank();

  lcd.init();
  lcd.backlight();

  nfc.begin();
  if (!nfc.getFirmwareVersion()) {
    lcd.print("Error PN532");
    Serial.println("No se encontro el PN532: revisar cables y llaves");
    while (true) {}
  }
  nfc.SAMConfig();
  mostrarEspera();
}

void loop() {
  disp.refreshDisplay();
  leerTarjeta();
  actualizarBuzzer();

  if (digitalRead(PIN_BOTON) == LOW) {   // borra el aviso
    mostrarEspera();
    sonando = false;
    digitalWrite(PIN_BUZZER, LOW);
    while (digitalRead(PIN_BOTON) == LOW) {}
    delay(30);
  }
}