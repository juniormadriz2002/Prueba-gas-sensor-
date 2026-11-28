#include <WiFi.h> // Incluye la librería nativa del ESP32 para conectar a redes Wi-Fi (solo 2.4 GHz)

// ============================================================================
// Monitor de Gas/Humo con sensor MQ-2, 4 LEDs, Buzzer y estado Wi-Fi
// Compatible con ESP32 core 1.0.6 | Enfoque didáctico sin bloquear con delay()
// ============================================================================

// Credenciales de la red Wi-Fi (debe ser una banda de 2.4 GHz, el ESP32 no soporta 5 GHz)
const char* SSID_WIFI = "TU_RED_WIFI";         // Nombre (SSID) de tu red Wi-Fi
const char* PASS_WIFI = "TU_CONTRASENA_WIFI";  // Contraseña de tu red Wi-Fi

// Definición de pines físicos en el ESP32
const int PIN_MQ2 = 34;           // GPIO 34: solo entrada analógica (ADC1). Ideal para leer el MQ-2
const int PIN_BUZZER = 33;        // GPIO 33: salida digital para controlar el buzzer
const int PIN_LED_INTERNO = 2;    // GPIO 2: LED integrado habitual en placas ESP32 (indica estado Wi-Fi)

const int PIN_LED_1 = 25;         // GPIO 25: LED indicador del Nivel 1 (presencia leve)
const int PIN_LED_2 = 26;         // GPIO 26: LED indicador del Nivel 2 (nivel moderado)
const int PIN_LED_3 = 27;         // GPIO 27: LED indicador del Nivel 3 (nivel alto)
const int PIN_LED_4 = 14;         // GPIO 14: LED indicador del Nivel 4 / Alarma crítica

// Umbrales del ADC (resolución de 12 bits: 0 a 4095). Ajústalos según tu entorno
// y si usas divisor resistivo (p. ej. 10k y 20k para proteger el pin de 3.3 V si el MQ-2 va a 5 V).
// Recuerda que el ADC del ESP32 puede saturarse antes de 3.3 V teóricos por no linealidad/tolerancias.
const int NIVEL_1 = 900;          // A partir de este valor promedio se enciende el LED 1
const int NIVEL_2 = 1500;         // A partir de este valor promedio se encienden los LEDs 1 y 2
const int NIVEL_3 = 2200;         // A partir de este valor promedio se encienden los LEDs 1, 2 y 3
const int ALARMA  = 2800;         // Nivel crítico: enciende los 4 LEDs y activa el pitido del buzzer

// Variables de control de tiempo (unsigned long = entero de 32 bits sin signo, solo positivos).
// Se usan con millis() para medir intervalos sin congelar el programa y manejar bien el salto
// a cero tras ~49.7 días encendido, siempre que la resta sea (ahora - ultimoTiempo >= intervalo).
unsigned long tiempoLectura = 0;        // Guarda la marca de millis() de la última lectura del sensor
unsigned long tiempoBuzzer = 0;         // Guarda la marca de millis() del último cambio del buzzer
unsigned long tiempoReconexionWifi = 0; // Guarda la marca de millis() del último intento de reconexión Wi-Fi
unsigned long tiempoLedWifi = 0;        // Guarda la marca de millis() del último parpadeo del LED interno

// Variables de estado del sistema
bool buzzerEncendido = false;   // Lleva la cuenta de si el buzzer está actualmente en pulso HIGH o LOW
bool ledWifiEncendido = false;  // Lleva la cuenta de si el LED interno está encendido o apagado al parpadear
int valorGas = 0;               // Almacena el valor promedio del sensor MQ-2 (escala ADC 0 - 4095)

// setup() se ejecuta UNA SOLA VEZ cuando el ESP32 se enciende o se reinicia
void setup() {
  Serial.begin(115200);       // Inicia la comunicación por el Monitor Serie a 115200 baudios

  // Configura la atenuación del ADC en PIN_MQ2 para ampliar el rango de lectura hacia ~3.3 V
  // (en la práctica puede saturarse un poco antes de 3.3 V por características del ADC del ESP32)
  analogSetPinAttenuation(PIN_MQ2, ADC_11db);

  // Configura cada pin de salida de forma explícita (sin bucles) para facilitar su lectura
  pinMode(PIN_LED_INTERNO, OUTPUT); // LED integrado como salida
  pinMode(PIN_LED_1, OUTPUT);       // LED 1 como salida
  pinMode(PIN_LED_2, OUTPUT);       // LED 2 como salida
  pinMode(PIN_LED_3, OUTPUT);       // LED 3 como salida
  pinMode(PIN_LED_4, OUTPUT);       // LED 4 como salida
  pinMode(PIN_BUZZER, OUTPUT);      // Buzzer como salida

  // Apaga todas las salidas al inicio para partir de un estado conocido y seguro
  digitalWrite(PIN_LED_INTERNO, LOW); // Apaga el LED integrado
  digitalWrite(PIN_LED_1, LOW);       // Apaga el LED 1
  digitalWrite(PIN_LED_2, LOW);       // Apaga el LED 2
  digitalWrite(PIN_LED_3, LOW);       // Apaga el LED 3
  digitalWrite(PIN_LED_4, LOW);       // Apaga el LED 4
  digitalWrite(PIN_BUZZER, LOW);      // Apaga el buzzer

  Serial.println("Esperando 5 segundos antes de iniciar..."); // Avisa en consola de la pausa inicial
  delay(5000); // Espera bloqueante única al arrancar (5000 ms = 5 segundos) antes de comenzar

  // Inicia la conexión a la red Wi-Fi en modo estación (cliente)
  Serial.print("Conectando a Wi-Fi: "); // Imprime etiqueta sin salto de línea
  Serial.println(SSID_WIFI);            // Imprime el nombre de la red configurada
  WiFi.mode(WIFI_STA);                  // Configura el ESP32 para conectarse a un router Wi-Fi existente
  WiFi.begin(SSID_WIFI, PASS_WIFI);     // Inicia el proceso de conexión con SSID y contraseña

  unsigned long inicioEspera = millis(); // Guarda el momento en que empieza la espera inicial de Wi-Fi
  // Espera hasta conectarse o hasta que pasen 15000 ms (15 segundos) para no quedarse trabado
  while (WiFi.status() != WL_CONNECTED && millis() - inicioEspera < 15000) {
    delay(500);          // Pausa breve de 0.5 s entre comprobaciones durante el arranque
    Serial.print(".");   // Dibuja un punto en el Monitor Serie mientras intenta conectar
  }
  Serial.println(); // Salto de línea al terminar la espera inicial

  // Informa en el Monitor Serie si logró conectarse en esos 15 segundos
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("Wi-Fi conectado! IP: "); // Texto previo a la dirección IP local
    Serial.println(WiFi.localIP());       // Muestra la IP asignada por el router al ESP32
  } else {
    Serial.println("No se pudo conectar al Wi-Fi en 15s; seguira intentando en loop."); // Aviso si no conectó aún
  }
}

// loop() se ejecuta continuamente en bucle mientras el ESP32 tenga alimentación
void loop() {
  unsigned long ahora = millis(); // Lee el cronómetro interno actual (en ms desde que arrancó la placa)

  // --- BLOQUE A: LED INTEGRADO PARRADEANDO RÁPIDO SI NO HAY WI-FI ---
  if (WiFi.status() != WL_CONNECTED) { // Entra si el ESP32 NO está conectado al Wi-Fi
    if (ahora - tiempoLedWifi >= 120) { // Revisa si ya pasaron al menos 120 ms desde el último cambio
      tiempoLedWifi = ahora;            // Actualiza la marca de tiempo (millis() NO vuelve a 0; solo guardamos la nueva hora)
      ledWifiEncendido = !ledWifiEncendido; // Invierte el booleano: si era true pasa a false y viceversa
      // Operador ternario: si ledWifiEncendido es true escribe HIGH, si es false escribe LOW
      digitalWrite(PIN_LED_INTERNO, ledWifiEncendido ? HIGH : LOW);
    }
  } else { // Si SÍ está conectado al Wi-Fi:
    ledWifiEncendido = false;           // Restablece el estado lógico a apagado
    digitalWrite(PIN_LED_INTERNO, LOW); // Mantiene apagado el LED integrado mientras haya conexión
  }

  // --- BLOQUE B: RECONEXIÓN AUTOMÁTICA DE WI-FI SIN BLOQUEAR ---
  // Si perdió el Wi-Fi y ya pasaron al menos 10000 ms (10 s) desde el último intento:
  if (WiFi.status() != WL_CONNECTED && ahora - tiempoReconexionWifi >= 10000) {
    tiempoReconexionWifi = ahora;       // Guarda el instante de este nuevo intento
    Serial.println("Wi-Fi desconectado, reintentando..."); // Informa por el Monitor Serie
    WiFi.disconnect();                  // Limpia el estado previo de conexión
    WiFi.begin(SSID_WIFI, PASS_WIFI);   // Vuelve a intentar conectar a la red
  }

  // --- BLOQUE C: LECTURA PROMEDIADA DEL SENSOR CADA 200 MS (SIN delay() BLOQUEANTE) ---
  if (ahora - tiempoLectura >= 200) { // Solo lee el sensor cuando han pasado al menos 200 ms
    tiempoLectura = ahora;            // Marca este instante como el nuevo punto de partida para los próximos 200 ms

    long suma = 0; // Acumulador grande (32 bits) para sumar 10 lecturas (hasta ~40950) sin desbordar un int básico
    for (int i = 0; i < 10; i++) {    // Repite la lectura 10 veces para promediar y reducir ruido/variaciones
      // suma += ... equivale a suma = suma + ... (no basta poner la suma sola sin guardarla en 'suma')
      suma += analogRead(PIN_MQ2);
    }
    valorGas = suma / 10; // Calcula el promedio de las 10 lecturas (sigue en escala ADC 0 - 4095)

    // Apaga todos los LEDs de nivel primero para limpiar el estado anterior de forma limpia y corta
    digitalWrite(PIN_LED_1, LOW); // Apaga LED 1
    digitalWrite(PIN_LED_2, LOW); // Apaga LED 2
    digitalWrite(PIN_LED_3, LOW); // Apaga LED 3
    digitalWrite(PIN_LED_4, LOW); // Apaga LED 4

    // Enciende cada LED de forma acumulativa según el umbral alcanzado por valorGas
    if (valorGas >= NIVEL_1) digitalWrite(PIN_LED_1, HIGH); // Enciende LED 1 si supera NIVEL_1
    if (valorGas >= NIVEL_2) digitalWrite(PIN_LED_2, HIGH); // Enciende LED 2 si supera NIVEL_2
    if (valorGas >= NIVEL_3) digitalWrite(PIN_LED_3, HIGH); // Enciende LED 3 si supera NIVEL_3
    if (valorGas >= ALARMA)  digitalWrite(PIN_LED_4, HIGH); // Enciende LED 4 si alcanza o supera ALARMA

    // Convierte el promedio ADC (0..4095) a un voltaje estimado en el pin (escala de 3.3 V).
    // Se usa 4095.0 (con decimal) para hacer división decimal (float) y no división entera.
    float voltaje = (valorGas / 4095.0) * 3.3;

    // Envía un resumen legible por el Monitor Serie para calibración y depuración
    Serial.print("Gas: ");
    Serial.print(valorGas);
    Serial.print(" | Voltaje: ");
    Serial.print(voltaje, 2); // Imprime el voltaje con 2 decimales
    Serial.print("V | Wi-Fi: ");
    Serial.println(WiFi.status() == WL_CONNECTED ? "OK" : "OFF"); // Muestra OK si hay Wi-Fi o OFF si no
  }

  // --- BLOQUE D: ALARMA SONORA INTERMITENTE CON BUZZER ---
  if (valorGas >= ALARMA) { // Si el nivel de gas/humo llegó al umbral crítico de alarma:
    if (ahora - tiempoBuzzer >= 180) { // Alterna el estado cada 180 ms sin detener el resto del programa
      tiempoBuzzer = ahora;            // Registra el momento del cambio actual (millis() sigue corriendo normal)
      buzzerEncendido = !buzzerEncendido; // Invierte el estado del buzzer (encendido <-> apagado)
      // Manda HIGH si buzzerEncendido es true, o LOW si es false (en buzzer activo genera pitido intermitente)
      digitalWrite(PIN_BUZZER, buzzerEncendido ? HIGH : LOW);
    }
  } else { // Si valorGas está por debajo de ALARMA (no hay alarma):
    buzzerEncendido = false;     // Asegura que el estado lógico quede apagado
    digitalWrite(PIN_BUZZER, LOW); // Mantiene el buzzer en silencio
  }
}
