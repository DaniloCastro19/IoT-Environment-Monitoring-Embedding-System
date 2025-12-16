#include <Arduino.h>
#include "WiFi.h"
#include <WiFiClientSecure.h>
#include <ESP32Servo.h>
#include "DHTesp.h"
#include <ESP32PWM.h>
#include <PubSubClient.h>
#define TS_ENABLE_SSL
#include "ThingSpeak.h"
#include "certs.h"

// WiFi Settings
const char* WIFI_NAME = "Wokwi-GUEST";
const char* WIFI_PASSWORD = "";
WiFiClientSecure thingspeak_wifi_client;
WiFiClientSecure mqtt_wifi_client;

// MQTT Broker Settings
const char* mqtt_client_id = "id-12345";
const char* eventsTopic = "default/room1/events";
const char* temperatureTopic = "default/room1/temperature";
const char* mqtt_server = "m6f4e920.ala.us-east-1.emqxsl.com";
const int mqtt_port = 8883;
const char* mqtt_user = "dan";
const char* mqtt_password = "DanSense1_@";

PubSubClient mqtt_client(mqtt_wifi_client);

// Thingspeak API Settings
const int channelID = 3202595;
const char* APIKey = "QR0D07E958SX7B5Z";
const char* serverDomain = "api.thingspeak.com";

// DHT Sensor
#define DHTPIN 12
DHTesp dht;
bool shouldSendData = false;
float lastTemperature = 0;
float lastHumidity = 0;

// Beep speaker config
#define SPEAKER_PIN 26
ESP32PWM pwm;

// Led
const int LED_PIN = 13;

// buttoms Config
const int ALERT_BUTTOM_PIN = 21;
const int SERVO_BUTTOM_PIN = 19;
int alertButtomOldValue = HIGH;
int servoButtomOldValue = HIGH;

// Servo config
Servo servo;
#define SERVO_PIN 22
const int SERVO_CLOSED = 0;
const int SERVO_OPENED = 179;

// Timers
unsigned long lastTempCheck = 0;
const unsigned long tempInterval = 2000; 
const unsigned long thingSpeakInterval = 15000;
enum NetworkState {
  NET_IDLE,
  NET_MQTT_CONNECTING,
  NET_THINGSPEAK_SENDING
};
NetworkState currentNetworkState = NET_IDLE;
unsigned long networkOperationStart = 0;
const unsigned long NETWORK_TIMEOUT = 10000;


// Alert & Buttoms Functions.
bool isAlertActive = false;

void throwAlert() {
  pwm.attachPin(SPEAKER_PIN, 2000, 8); // pin, freq, resolution
  pwm.writeScaled(128);
  digitalWrite(LED_PIN, HIGH);
  isAlertActive = true;
}
void desactivateAlert(){
  pwm.detachPin(SPEAKER_PIN);
  digitalWrite(LED_PIN, LOW);
  isAlertActive = false;
}

void alertButtomPressed(int alertButtomNewValue) {
  if(alertButtomNewValue != alertButtomOldValue)
  {
    if(alertButtomNewValue == LOW)
    {
      Serial.println("The button is pressed.");
      throwAlert();
    }
    else
    {
      Serial.println("The button is released.");
      desactivateAlert();
    }
    // Remember the value for the next time.
    alertButtomOldValue = alertButtomNewValue;
  }
}

void toggleServo(int servoButtomNewValue) {
  if (servoButtomNewValue == LOW){
    Serial.println("Servo button pressed.");
    servo.write(SERVO_OPENED);
    delay(500);
  }
  servo.write(SERVO_CLOSED);
}

// Temperature & Humidity Functions
bool sendDataToThingsSpeakAPI(float temperature, float humidity){

  ThingSpeak.setField(1, temperature);
  ThingSpeak.setField(2, humidity);
  int requestCode = ThingSpeak.writeFields(channelID, APIKey);

  if(requestCode == 200){
    Serial.println("[200]: Data pushed to ThingSpeak");
    return true;
  }else {
    Serial.println("Data push error : " + String(requestCode));
    return false;
  }
}

void checkTemperature() {

  TempAndHumidity data = dht.getTempAndHumidity();
  float temperature = data.temperature;
  float humidity = data.humidity;

  if (temperature > 35){
    Serial.print("Temperature: ");
    Serial.print(temperature);
    Serial.println("ºC -> Exceeds normal levels, activating alerts.");
    if (!isAlertActive){
      throwAlert();
    }
  } else {
    Serial.print("Temperature: ");
    Serial.print(temperature);
    Serial.println("ºC -> Stable levels.");
    if (isAlertActive){
      desactivateAlert();
    }
  }

  String payload = String(temperature);
  mqtt_client.publish(temperatureTopic, payload.c_str());

  lastTemperature = data.temperature;
  lastHumidity = data.humidity;
  shouldSendData = true;
}


// MQTT Broker communication
void handleMQTT() {
  if (!mqtt_client.connected()) {
    if (currentNetworkState == NET_IDLE) {
      currentNetworkState = NET_MQTT_CONNECTING;
      networkOperationStart = millis();
      Serial.println("Attempting MQTT connection...");
    }
    if (currentNetworkState == NET_MQTT_CONNECTING) {
      if (mqtt_client.connect(mqtt_client_id, mqtt_user, mqtt_password)) {
        Serial.println("Connected to MQTT Broker");
        mqtt_client.subscribe(eventsTopic);
        mqtt_client.subscribe(temperatureTopic);
        mqtt_client.publish(eventsTopic, "New client connected", true);
        currentNetworkState = NET_IDLE;
      } else if (millis() - networkOperationStart > NETWORK_TIMEOUT) {
        Serial.println("MQTT connection timeout");
        currentNetworkState = NET_IDLE;
      }
    }
  } else {
    mqtt_client.loop();
  }
}

void callback(char* topic, byte* payload, unsigned int length ) {
  Serial.print("Message arrived on topic:");
  Serial.print(topic);
  Serial.print(". Message: ");
  
  String message;
  for(int i = 0; i < length; i++) {
    message += (char)payload[i];
  }
  Serial.println(message);

  if (String(topic) == eventsTopic){
    if(message == "alert"){
      Serial.println("Throw alert vía remote");
      throwAlert();
    } else if (message == "servo") {
      Serial.println("Activating servo vía remote");
      toggleServo(0);
    } 
  }
}



void setup() {
  Serial.begin(115200);

  // WiFi init
  WiFi.begin(WIFI_NAME, WIFI_PASSWORD); 
  while(WiFi.status() != WL_CONNECTED){
    Serial.println(("WiFi not connected yet."));
  }
  mqtt_wifi_client.setCACert(emqx_cert);

  // Thingspeak init
  thingspeak_wifi_client.setCACert(thingspeak_root_ca);
  ThingSpeak.begin(thingspeak_wifi_client);


  // DHT22 Init
  dht.setup(DHTPIN, DHTesp::DHT22);

  // Initialize servo
  servo.attach(SERVO_PIN);
  servo.write(SERVO_CLOSED);

  // Pines config
  pinMode(SPEAKER_PIN, OUTPUT);
  pinMode(ALERT_BUTTOM_PIN, INPUT_PULLUP);
  pinMode(SERVO_BUTTOM_PIN, INPUT_PULLUP);
  pinMode(LED_PIN, OUTPUT);

  // MQTT Broker Init
  mqtt_client.setServer(mqtt_server, mqtt_port);
  mqtt_client.setCallback(callback);

  Serial.println("System Initialized");
}

void loop() {
  static unsigned long lastDataSendAttempt = 0;

  int alertButtomNewValue = digitalRead(ALERT_BUTTOM_PIN);
  int servoButtomNewValue = digitalRead(SERVO_BUTTOM_PIN);
  alertButtomPressed(alertButtomNewValue);
  toggleServo(servoButtomNewValue);

  handleMQTT();

  unsigned long currentMillis = millis();
  if (currentMillis - lastTempCheck >= tempInterval) {
    lastTempCheck = currentMillis;
    checkTemperature();
  }
  
 if (shouldSendData) {
    if (currentNetworkState == NET_IDLE) {
      if (currentMillis - lastDataSendAttempt >= thingSpeakInterval) {
        currentNetworkState = NET_THINGSPEAK_SENDING;
        networkOperationStart = millis();
        lastDataSendAttempt = currentMillis;
        Serial.println("Attempting to send data to ThingSpeak...");
      }
    }
    if (currentNetworkState == NET_THINGSPEAK_SENDING) {
      if (sendDataToThingsSpeakAPI(lastTemperature, lastHumidity)) {
        shouldSendData = false;
        currentNetworkState = NET_IDLE;
      } else if (millis() - networkOperationStart > NETWORK_TIMEOUT) {
        Serial.println("ThingSpeak send timeout, will retry later");
        currentNetworkState = NET_IDLE;
      }
    }
  }
  delay(10);
}
