/*
 * ============================================================================
 *  PROYECTO: AutoGuard 3.0 — Sistema IoT de Asistencia al Estacionamiento
 *            y Alerta Perimetral de Proximidad
 * ============================================================================
 *  Hardware:
 *   - Microcontrolador: Arduino UNO R3 (ATmega328P)
 *   - Sensor:           Ultrasónico HC-SR04 (TRIG -> D9, ECHO -> D10)
 *   - Actuadores:       LED Verde (D2), LED Amarillo (D3), LED Rojo (D4) y
 *                       Buzzer Pasivo (D8), todos con resistencia de 220 Ohm a GND.
 *   - Entrada:          Pulsador táctil en D7 con resistencia pull-up interna.
 *  Comunicación:
 *   - Puerto Serie UART a 9600 baudios (TX de tramas JSON / RX de comandos).
 * ============================================================================
 */

// ============================================================================
// 1. DECLARACIÓN DE PINES DE ENTRADA Y SALIDA
// ============================================================================
const int PIN_TRIG         = 9;   // Salida digital: dispara el pulso ultrasónico
const int PIN_ECHO         = 10;  // Entrada digital: mide duración del eco recibido
const int PIN_LED_VERDE    = 2;   // Salida digital: indica zona segura / vigilancia
const int PIN_LED_AMARILLO = 3;   // Salida digital: indica precaución / calibración
const int PIN_LED_ROJO     = 4;   // Salida digital: indica peligro / alarma activa
const int PIN_BUZZER       = 8;   // Salida PWM: alerta sonora de frecuencia variable
const int PIN_BOTON        = 7;   // Entrada digital: pulsador para alternar modos

// ============================================================================
// 2. CONSTANTES DE CALIBRACIÓN Y TEMPORIZACIÓN
// ============================================================================
// Umbrales de distancia en centímetros para el Modo Activo (escalados a maqueta)
const int ZONA_VERDE    = 30;     // > 30 cm: espacio libre (sin alerta sonora)
const int ZONA_AMARILLA = 15;     // 16 a 30 cm: precaución (bip lento)
const int ZONA_CRITICA  = 6;      // <= 6 cm: peligro inminente (tono continuo)

// Parámetros de detección para el Modo Pasivo (vigilancia perimetral)
const int DIST_MAX_VIGILANCIA  = 40;    // Distancia base máxima por defecto (cm)
const int MARGEN_MINIMO        = 2;     // Tolerancia mínima absoluta (cm)
const int MARGEN_PORCENTAJE    = 25;    // Margen dinámico (25% de la distancia base)
const int LECTURAS_PARA_ALARMA = 2;     // Lecturas consecutivas para confirmar intrusión
const unsigned long DURACION_ALARMA = 3000; // Retención de alarma tras detección (ms)

// Parámetros de muestreo, filtrado y comunicación serie
const int MUESTRAS                = 3;      // Cantidad de lecturas promediadas por ciclo
const unsigned long TIMEOUT_ECHO  = 25000;  // Tiempo límite de espera de eco (~4 m)
const unsigned long TIEMPO_REBOTE = 50;     // Filtro anti-rebote del pulsador (ms)
const unsigned long INTERVALO_TX  = 250;    // Período de envío JSON hacia Node.js (ms)

// ============================================================================
// 3. VARIABLES GLOBALES DE ESTADO
// ============================================================================
enum Modo { MODO_ACTIVO, MODO_PASIVO };     // Estados operativos posibles del sistema

Modo modoActual       = MODO_ACTIVO;        // El sistema inicia en modo estacionamiento
int distanciaBase     = DIST_MAX_VIGILANCIA;// Referencia calibrada en modo pasivo
int lecturasSeguidas  = 0;                  // Contador de detecciones consecutivas
bool alarmaActiva     = false;              // Flag de estado de alarma en modo pasivo
bool buzzerSilenciado = false;              // Flag de mute remoto desde Dashboard Web
String estadoActual   = "VERDE";            // Etiqueta textual del estado para telemetría

unsigned long ultimaDeteccion   = 0;        // Marca de tiempo (millis) de última intrusión
unsigned long ultimoEnvioSerial = 0;        // Marca de tiempo (millis) del último JSON TX
int ultimoEstadoBoton           = HIGH;     // Estado lógico previo del pulsador
unsigned long ultimoCambioBoton = 0;        // Marca de tiempo del último flanco válido

// ============================================================================
// 4. CONFIGURACIÓN INICIAL (setup)
// ============================================================================
void setup() {
  Serial.begin(9600);                       // Inicializa puerto serie UART a 9600 bps

  pinMode(PIN_TRIG, OUTPUT);                // Configura TRIG como salida
  pinMode(PIN_ECHO, INPUT);                 // Configura ECHO como entrada
  pinMode(PIN_LED_VERDE, OUTPUT);           // Configura LEDs como salidas digitales
  pinMode(PIN_LED_AMARILLO, OUTPUT);
  pinMode(PIN_LED_ROJO, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);              // Configura buzzer como salida
  pinMode(PIN_BOTON, INPUT_PULLUP);         // Activa resistencia interna (LOW = presionado)

  apagarSalidas();                          // Garantiza estado inicial seguro apagado
}

// ============================================================================
// 5. BUCLE PRINCIPAL DE CONTROL (loop)
// ============================================================================
void loop() {
  // 5.1 Escuchar comandos remotos provenientes del Dashboard Web (Node.js)
  procesarComandosSerial();

  // 5.2 Verificar pulsación física en la protoboard con anti-rebote
  if (botonPresionado()) {
    cambiarModo();
  }

  // 5.3 Adquirir distancia promediada desde el sensor HC-SR04
  int distancia = medirDistancia(MUESTRAS);

  // 5.4 Ejecutar máquina de estados según el modo operativo vigente
  if (modoActual == MODO_ACTIVO) {
    ejecutarModoActivo(distancia);
  } else {
    ejecutarModoPasivo(distancia);
  }

  // 5.5 Transmitir trama JSON periódicamente sin bloquear el flujo (millis)
  if (millis() - ultimoEnvioSerial >= INTERVALO_TX) {
    ultimoEnvioSerial = millis();
    enviarTelemetriaJSON(distancia);
  }
}

// ============================================================================
// 6. FUNCIONES DE COMUNICACIÓN SERIAL BIDIRECCIONAL (UART)
// ============================================================================

// Serializa y envía por puerto serie el estado actual en formato JSON válido
void enviarTelemetriaJSON(int distancia) {
  Serial.print("{\"modo\":\"");
  Serial.print(modoActual == MODO_ACTIVO ? "ACTIVO" : "PASIVO");
  Serial.print("\",\"distancia\":");
  Serial.print(distancia);
  Serial.print(",\"estado\":\"");
  Serial.print(estadoActual);
  Serial.print("\",\"alarma\":");
  Serial.print(alarmaActiva ? "true" : "false");
  Serial.print(",\"silencio\":");
  Serial.print(buzzerSilenciado ? "true" : "false");
  Serial.print(",\"base\":");
  Serial.print(distanciaBase);
  Serial.println("}");
}

// Lee caracteres recibidos desde Node.js para controlar actuadores remotamente
void procesarComandosSerial() {
  while (Serial.available() > 0) {
    char cmd = Serial.read();
    if (cmd == 'M' || cmd == 'm') {
      cambiarModo();                        // Alterna entre modo Activo y Pasivo
    } else if (cmd == 'S' || cmd == 's') {
      buzzerSilenciado = !buzzerSilenciado; // Alterna silencio del buzzer
      if (buzzerSilenciado) noTone(PIN_BUZZER);
    } else if (cmd == 'T' || cmd == 't') {
      ejecutarTestActuadores();             // Ejecuta prueba visual y sonora
    }
  }
}

// Enciende todos los LEDs y el buzzer brevemente para verificación de hardware
void ejecutarTestActuadores() {
  actualizarLeds(true, true, true);
  if (!buzzerSilenciado) tone(PIN_BUZZER, 1500);
  delay(800);
  apagarSalidas();
}

// ============================================================================
// 7. FUNCIONES DE ADQUISICIÓN Y FILTRADO DEL SENSOR ULTRASÓNICO
// ============================================================================

// Dispara un pulso de 10 us y calcula la distancia en cm (-1 si hay timeout)
int medirUnaVez() {
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);

  long duracion = pulseIn(PIN_ECHO, HIGH, TIMEOUT_ECHO);
  if (duracion == 0) return -1;
  return (int)(duracion * 0.0343 / 2);      // Conversión tiempo ida/vuelta a cm
}

// Toma 'muestras' lecturas, descarta errores (-1) y devuelve el promedio
int medirDistancia(int muestras) {
  long suma = 0;
  int validas = 0;

  for (int i = 0; i < muestras; i++) {
    int lectura = medirUnaVez();
    if (lectura != -1) {
      suma += lectura;
      validas++;
    }
    delay(20);                              // Evita interferencia por ecos residuales
  }
  return (validas == 0) ? -1 : (suma / validas);
}

// ============================================================================
// 8. FUNCIONES DE LÓGICA DE CONTROL (MODO ACTIVO Y MODO PASIVO)
// ============================================================================

// Evalúa umbrales de estacionamiento y regula frecuencia de LEDs y buzzer
void ejecutarModoActivo(int distancia) {
  alarmaActiva = false;

  if (distancia == -1 || distancia > ZONA_VERDE) {
    estadoActual = "VERDE";
    actualizarLeds(true, false, false);
    noTone(PIN_BUZZER);
  } else if (distancia > ZONA_AMARILLA) {
    estadoActual = "AMARILLA";
    actualizarLeds(false, true, false);
    emitirAlerta(1000, 500);                // Bip lento cada 500 ms
  } else if (distancia > ZONA_CRITICA) {
    estadoActual = "ROJA";
    actualizarLeds(false, false, true);
    emitirAlerta(1500, 150);                // Bip rápido cada 150 ms
  } else {
    estadoActual = "CRITICA";
    actualizarLeds(false, false, true);
    emitirAlerta(2000, 0);                  // Tono continuo de alerta máxima
  }
}

// Monitorea intrusiones respecto a la distancia base calibrada
void ejecutarModoPasivo(int distancia) {
  int margen = max(MARGEN_MINIMO, distanciaBase * MARGEN_PORCENTAJE / 100);
  bool objetoCerca = (distancia != -1 && distancia < distanciaBase - margen);

  if (objetoCerca) {
    lecturasSeguidas++;
  } else {
    lecturasSeguidas = 0;
  }

  // Dispara alarma solo tras confirmar dos lecturas seguidas (filtro anti-ruido)
  if (lecturasSeguidas >= LECTURAS_PARA_ALARMA) {
    alarmaActiva = true;
    ultimaDeteccion = millis();
  }

  // Apaga la alarma automáticamente tras transcurrir DURACION_ALARMA sin intrusos
  if (alarmaActiva && (millis() - ultimaDeteccion > DURACION_ALARMA)) {
    alarmaActiva = false;
  }

  if (alarmaActiva) {
    estadoActual = "ALARMA";
    actualizarLeds(false, false, true);
    emitirAlerta(1800, 200);
  } else {
    estadoActual = "VIGILANDO";
    actualizarLeds(false, false, false);
    digitalWrite(PIN_LED_VERDE, (millis() / 500) % 2); // Parpadeo de testigo activo
    noTone(PIN_BUZZER);
  }
}

// Alterna el modo operativo y dispara calibración al ingresar a Modo Pasivo
void cambiarModo() {
  apagarSalidas();
  if (modoActual == MODO_ACTIVO) {
    modoActual = MODO_PASIVO;
    calibrarModoPasivo();
  } else {
    modoActual = MODO_ACTIVO;
    alarmaActiva = false;
  }
}

// Toma 5 muestras para establecer la distancia de referencia del entorno
void calibrarModoPasivo() {
  estadoActual = "CALIBRANDO";
  enviarTelemetriaJSON(-1);                 // Informa estado al Dashboard Web
  actualizarLeds(false, true, false);
  delay(1500);

  int base = medirDistancia(5);
  if (base == -1 || base > DIST_MAX_VIGILANCIA) {
    base = DIST_MAX_VIGILANCIA;
  }
  distanciaBase = base;
  alarmaActiva = false;

  if (!buzzerSilenciado) tone(PIN_BUZZER, 1200, 200);
  delay(250);
  actualizarLeds(false, false, false);
}

// ============================================================================
// 9. FUNCIONES AUXILIARES DE HARDWARE (ACTUADORES Y PULSADOR)
// ============================================================================

// Controla simultáneamente el estado lógico de los tres LEDs indicadores
void actualizarLeds(bool verde, bool amarillo, bool rojo) {
  digitalWrite(PIN_LED_VERDE, verde ? HIGH : LOW);
  digitalWrite(PIN_LED_AMARILLO, amarillo ? HIGH : LOW);
  digitalWrite(PIN_LED_ROJO, rojo ? HIGH : LOW);
}

// Genera tonos intermitentes o continuos sin bloquear la ejecución (millis)
void emitirAlerta(int frecuencia, int intervalo) {
  if (buzzerSilenciado) {
    noTone(PIN_BUZZER);
    return;
  }

  static unsigned long ultimoCambio = 0;
  static bool sonando = false;

  if (intervalo == 0) {
    tone(PIN_BUZZER, frecuencia);
    return;
  }

  if (millis() - ultimoCambio >= (unsigned long)intervalo) {
    ultimoCambio = millis();
    sonando = !sonando;
    if (sonando) tone(PIN_BUZZER, frecuencia);
    else noTone(PIN_BUZZER);
  }
}

// Apaga todos los LEDs y detiene cualquier señal PWM en el buzzer
void apagarSalidas() {
  actualizarLeds(false, false, false);
  noTone(PIN_BUZZER);
}

// Detecta una pulsación válida aplicando filtro anti-rebote por software
bool botonPresionado() {
  int lectura = digitalRead(PIN_BOTON);
  bool presionado = false;

  if (lectura != ultimoEstadoBoton && (millis() - ultimoCambioBoton > TIEMPO_REBOTE)) {
    ultimoCambioBoton = millis();
    if (lectura == LOW) presionado = true;
    ultimoEstadoBoton = lectura;
  }
  return presionado;
}