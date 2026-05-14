#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <DHT.h>
#include <Adafruit_INA219.h>
#include <Wire.h>
#include <ArduinoJson.h>

#define SSID ""                         // WLAN-SSID
#define PASSWORD ""                     // WLAN-Passwort
const int DHTTYPE = DHT22;              // Klimasensor Typ
#define DHTTEMPERATURECORRECTION 2.0    // Korrekturwert für die Temperaturmessung
#define I2C_SDA 14                      // I2C SDA Pin
#define I2C_SCL 13                      // I2C SCL Pin
#define DHTPIN 21                       // Klimasensor Pin
#define RELAIS_PIN 47                   // Relais Pin

// Webseite
const char webpage[] PROGMEM = R"rawliteral(
  <!DOCTYPE html>
  <html>
      <head>
          <title>Abluftsteuerungssystem</title>
      </head>
      <body style='background-color: #eeeeee;'>
          <h1>Abluftsteuerungssystem</h1>
          <p>Temperatur: <span id='temperature'></span>°C</p>
          <p>Kamin-Status: <span id='kaminState'></span></p>
          <p>Spannung: <span id='voltage'></span>V</p>
          <p>Fenster-Status: <span id='windowState'></span></p>
          <p>Abluftsystem: <span id='airsystemState'></span></p>
      </body>
      <script>
          var webSocket;
          
          function init() {
              webSocket = new WebSocket('ws://' + window.location.hostname + ':81/');
              
              webSocket.onmessage = function(event) {
                  var jsonObject = JSON.parse(event.data);
                  console.log(jsonObject);
                  document.getElementById('temperature').innerHTML = jsonObject.temperature.toFixed(2);
                  document.getElementById('voltage').innerHTML = jsonObject.voltage.toFixed(2);
                  document.getElementById('kaminState').innerHTML = jsonObject.temperature.toFixed(2) > 25 ? 'An' : 'Aus';
                  document.getElementById('windowState').innerHTML = jsonObject.voltage > 0 ? 'Geschlossen ' : 'Offen';
                  document.getElementById('airsystemState').innerHTML = jsonObject.relayState == 1 ? 'An' : 'Aus';
              };
          }
          
          window.onload = function(event) {
              init();
              webSocket.onopen = function() {
                  console.log('WebSocket-Verbindung hergestellt');
              };
              webSocket.onerror = function(error) {
                  console.error('WebSocket-Fehler: ', error);
              };
          };
      </script>
  </html>
)rawliteral";

WebServer server(80);
WebSocketsServer webSocket = WebSocketsServer(81);
StaticJsonDocument<200> jsonDoc;
DHT klimateSensor(DHTPIN, DHTTYPE);
Adafruit_INA219 multimeter;
float temperature = 0.0;
float voltage = 0.0;
int relayState = LOW;

void setRelayState(int state)
{
  digitalWrite(RELAIS_PIN, state);
  relayState = digitalRead(RELAIS_PIN);
}

float round(float value, int decimalPlaces)
{
  float multiplier = pow(10.0, decimalPlaces);
  return round(value * multiplier) / multiplier;
}

void onWebSocketEvent(uint8_t num, WStype_t type, uint8_t *payload, size_t length)
{
  String message = String((char *)payload);

  switch (type)
  {
  case WStype_DISCONNECTED:
    Serial.printf("[%u] Disconnected!\n", num);
    break;
  case WStype_CONNECTED:
    Serial.printf("[%u] Connected from %s\n", num, webSocket.remoteIP(num).toString().c_str());
    break;
  case WStype_TEXT:
    Serial.printf("[%u] Received Text: %s\n", num, message);
    break;
  default:
    Serial.printf("[%u] Received unknown type: %d\n", num, type);
    break;
  }
}

void setup()
{
  // Peripherie initialisieren
  Serial.begin(115200);
  Wire.begin(I2C_SDA, I2C_SCL);
  klimateSensor.begin();
  multimeter.begin();
  pinMode(RELAIS_PIN, OUTPUT);

  // WLAN-Verbindung initialisieren
  WiFi.mode(WIFI_STA); // WIFI_AP für Access Point Modus, STA für Station
  WiFi.begin(SSID, PASSWORD);
  Serial.printf("Mit WLAN: %s verbinden", SSID);
  while (WiFi.status() != WL_CONNECTED)
  {
    delay(500);
    Serial.print(".");
  }
  Serial.printf("\nMit %s verbunden. IP-Adresse des ESP: ", SSID);
  Serial.println(WiFi.localIP());

  // Webserver initialisieren
  server.onNotFound([]() { server.send(404, "text/plain", "Route wurde nicht gefunden!"); });
  server.on("/", []() { server.send(200, "text/html", webpage); });
  server.begin();

  // WebSocket-Server initialisieren
  webSocket.begin();
  webSocket.onEvent(onWebSocketEvent);
}

void loop()
{
  server.handleClient();
  webSocket.loop();

  // Sensorwerte mit zwei Nachkommastellen lesen
  temperature = round((float)klimateSensor.readTemperature(), 2) - DHTTEMPERATURECORRECTION;
  voltage = round((float)multimeter.getBusVoltage_V(), 2);
  relayState = digitalRead(RELAIS_PIN);
  Serial.println("Temperatur: " + String(temperature) + "°C, Spannung: " + String(voltage) + "V" + "Relais-Status: " + String(relayState));

  // System-Logik
  if (temperature > 25.0 && voltage > 0.0)
  {
    setRelayState(LOW); // Haube einschalten
  }
  else
  {
    setRelayState(HIGH); // Haube ausschalten
  }

  // JSON-Daten erstellen
  JsonObject sendDTO = jsonDoc.to<JsonObject>();
  sendDTO["temperature"] = temperature;
  sendDTO["voltage"] = voltage;
  sendDTO["relayState"] = relayState;

  String sendJsonString = "";
  serializeJson(jsonDoc, sendJsonString);
  webSocket.broadcastTXT(sendJsonString);

  delay(1000);
}