/*
    This sketch establishes a TCP connection to a "quote of the day" service.
    It sends a "hello" message, and then prints received data.
*/

#include <ESP8266WiFi.h>

#ifndef STASSID
#define STASSID "your-ssid"
#define STAPSK "your-password"
#endif

const char* ssid = STASSID;
const char* password = STAPSK;

const char* host = "djxmmx.net";
const uint16_t port = 17;

void setup() {
  Serial.begin(115200);

  // We start by connecting to a WiFi network

  Serial.println();
  Serial.println();
  Serial.print("Connecting to ");
  Serial.println(ssid);

  /* Explicitly set the ESP8266 to be a WiFi-client, otherwise, it by default,
     would try to act as both a client and an access-point and could cause
     network-issues with your other WiFi-devices on your WiFi-network. */
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("");
  Serial.println("WiFi connected");
  Serial.println("IP address: ");
  Serial.println(WiFi.localIP());
}

void loop() {
  static unsigned long last = 0xffffffff;

  const unsigned long now = millis();
  if (now - last < 300000) {
    return;  // execute once every 5 minutes, don't flood remote service
  }

  last = now;

  Serial.print("connecting to ");
  Serial.print(host);
  Serial.print(':');
  Serial.println(port);

  // Use WiFiClient class to create TCP connections
  WiFiClient client;
  if (!client.connect(host, port)) {
    Serial.println("connection failed");
    delay(5000);
    return;
  }

  // wait for data to be available
  unsigned long timeout = millis();
  for (;;) {
    auto available = client.available();
    if (available == 0) {
      if (millis() - timeout > 5000) {
        Serial.println(">>> Client Timeout !");
        break;
      }
      continue;
    }

    // not testing 'client.connected()' since we do not need to send data here
    timeout = millis();
    while (available--) {
      char ch = static_cast<char>(client.read());
      Serial.print(ch);
    }
  }

  // Close the connection
  Serial.println("closing the connection");
  Serial.println();
  client.stop();
}
