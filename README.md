# FIREGUARD-SL: Smart Fire Warning System

**Live dashboard:** https://conrad643.github.io/FIREGUARD-SL/
**Module:** Fundamentals of Computer Systems and Internet of Things, Limkokwing University Sierra Leone
**Licence:** MIT (see `LICENSE`)

FIREGUARD-SL is a low cost Internet of Things (IoT) device that watches the temperature inside a home, sounds a local alarm when it detects signs of fire, and shows the live state of the home on a phone, so that a family can act even when nobody is in the room.

---

## 1. Problem statement and purpose

**The problem.** House fires are frequent in Sierra Leone. The National Fire Force reported 436 fire incidents between January and October 2025 ([MoICE, 2025](https://moice.gov.sl/?p=1858)). In crowded communities such as Kroo Bay and Susan's Bay, fires spread fast because houses are close together, cooking is done with charcoal and kerosene, candles are used during power cuts, and electrical connections are often unsafe. Most of these homes have no smoke or heat alarm at all, and a fire that starts while people are asleep, or out of the house, is noticed too late.

**Who it is for.** Low income households in Freetown (parents, children and elderly relatives), small shops and landlords of compound houses. The setting is a single room or small house with WiFi or a phone hotspot available some of the time.

**Why IoT fits.** A plain alarm only helps the people who can hear it. FIREGUARD-SL senses heat, decides locally, and also sends the readings over the internet, so a parent at the market or a neighbour can see the warning and call for help. Because the decision is made on the device, the local alarm keeps working when the internet or WiFi is down.

**How success is measured.**

| Measure | Target |
|---|---|
| Time from crossing a threshold to buzzer sounding | under 3 seconds |
| Time from device reading to phone dashboard | under 5 seconds |
| Repeated demonstrations that complete the full cycle | 10 out of 10 |
| Local alarm still works with WiFi switched off | yes |
| Dashboard shows "Device offline" after the device is unplugged | within 15 seconds |
| A non technical user can say what the dashboard is telling them | yes, tested with 3 people |

## 2. How it works

```
 SENSE                 PROCESS (ESP32)                    ACT                    TRANSMIT
 DHT11 every 2 s  ->   temperature thresholds        ->   green / yellow / red   ->  MQTT (JSON)  ->  phone dashboard
                       + rise in the last 60 s            LEDs + buzzer                               |
                                                                           <-  test / silence commands
```

**Alarm rules.** We use a fixed temperature limit together with a "rate of rise" check, which is the same idea used by professional heat detectors. A fire makes the temperature climb quickly, so the device can warn before the room becomes very hot.

| State | Rule | In the house | On the phone |
|---|---|---|---|
| SAFE | below the limits | green LED | green card |
| WARNING | 38 °C or more, or a rise of 4 °C within a minute | yellow LED, short beeps | yellow card with steps to check the room |
| DANGER | 45 °C or more, or a rise of 8 °C within a minute | red LED, continuous buzzer | red card, steps to leave, one tap call to the Fire Force (113, Freetown HQ 300) |
| FAULT | sensor stops answering | yellow LED | "sensor problem" with steps to fix |
| OFFLINE | no data for 15 s, or broker reports the device gone | alarm still works locally | grey card explaining the house alarm still works |

The DHT11 can only read up to 50 °C, so both limits are kept below that. Normal room temperature in Freetown is about 26 to 33 °C.

**Edge conditions and recovery.**
* WiFi or internet lost: the alarm keeps working, the device reconnects by itself every 10 seconds.
* Device unplugged: the MQTT "Last Will" message tells the dashboard at once that the device is offline.
* Sensor unplugged or faulty: FAULT state instead of a false SAFE.
* Phone page reloaded: the last 10 minutes of readings and the alert list are kept on the phone.
* Silence button: only quiets the buzzer for 2 minutes, lights stay on, and silence is cancelled straight away if WARNING becomes DANGER.

## 3. Hardware

| Part | Qty | Purpose |
|---|---|---|
| ESP32 DevKit (30 pin) | 1 | controller with WiFi |
| DHT11 temperature and humidity sensor | 1 | sensing |
| Active buzzer | 1 | audible alarm |
| LEDs: green, yellow, red | 3 | visible state |
| 220 Ω resistors | 3 | protect the LEDs |
| Breadboard and jumper wires | 1 set | connections |
| USB C cable and power bank or charger | 1 | power |

The step by step breadboard layout is in `docs/FIREGUARD_SL_Correct_Build.png`. The ESP32 sits across the middle gap of the breadboard, and every connection uses its 3V3 side, so each pin has a free hole beside it. No Arduino board is needed: the ESP32 is the controller.

| Part pin | ESP32 pin |
|---|---|
| DHT11 + / DATA / minus | 3V3 / D4 / GND |
| Buzzer + / minus | D18 / GND |
| Green, yellow, red LED (long leg, through 220 Ω) | D23, D22, D21 |
| All LED short legs | GND |

## 4. Repository contents

| Path | What it is |
|---|---|
| `index.html` | the phone dashboard app: one self contained file (page, style and code) |
| `manifest.json`, `service-worker.js`, icons | lets the dashboard be added to the home screen |
| `firmware/FIREGUARD_SL_ESP32/` | Arduino sketch for the real device |
| `simulation/wokwi/` | the same sketch set up for the Wokwi simulator |
| `docs/` | breadboard layout picture and app screenshots |

## 5. How to run it

**Simulation first (Wokwi).**
1. Go to wokwi.com, start a new ESP32 project.
2. Replace `sketch.ino` and `diagram.json` with the files in `simulation/wokwi/`, and add a `libraries.txt` tab with the same content.
3. Press play. Click the DHT22 part and drag the temperature slider up to 40 °C and then 50 °C. The LEDs, buzzer and live dashboard change.
4. Save the project and copy its link into section 8.

**Real device.**
1. Arduino IDE: install the "esp32" board package, choose "ESP32 Dev Module", install the libraries "DHT sensor library" (Adafruit) and "PubSubClient".
2. Open `firmware/FIREGUARD_SL_ESP32/FIREGUARD_SL_ESP32.ino`, type the WiFi name and password (2.4 GHz only), upload.
3. Serial Monitor at 115200 shows one JSON reading every 2 seconds.

**Phone.** Open the dashboard link. On iPhone use Share, then "Add to Home Screen". On Android use the menu, then "Install app" or "Add to Home screen". It then opens like a normal app.

## 6. Data format (open and interoperable)

All data uses open standards: MQTT for transport, JSON for messages, CSV for download.

Topic `fireguard-sl/conrad643/readings`, every 2 seconds:

```json
{"temperature":31.4,"humidity":66.0,"rise":0.6,"status":"SAFE","reason":"","silenced":false,"uptime":1234}
```

| Field | Meaning |
|---|---|
| temperature | degrees Celsius, `null` on sensor fault |
| humidity | percent relative humidity |
| rise | change in °C over the last 60 s |
| status | SAFE, WARNING, DANGER, FAULT or STARTING |
| reason | short text explaining WARNING or DANGER |
| silenced | true while the buzzer is silenced |
| uptime | seconds since the device started |

Topic `.../status`: `online` or `offline` (retained). Topic `.../cmd`: `test` or `silence`.
The dashboard's "Download readings (CSV)" button exports `time, temperature_c, humidity_pct, rise_c_per_min, status`, which opens in Excel, Google Sheets, R or Python. Any other system that speaks MQTT can subscribe to the same topic.

## 7. Digital Public Goods alignment

| Standard | How FIREGUARD-SL meets it |
|---|---|
| Open licensing | All code, the firmware, the simulation and the documents are released under the MIT licence. |
| Documentation | This README covers the problem, users, wiring, setup, data format and safety. The code is commented in plain English. |
| Open data formats and interoperability | MQTT, JSON and CSV, all open standards, with the message format documented above. No vendor lock in: any MQTT broker can be used by changing one line. |
| Do no harm | See below. |

**Do no harm analysis for this deployment.**

| Risk | Where it comes from | Mitigation applied |
|---|---|---|
| Privacy: the readings reveal when a home is occupied or empty (for example, cooking times) | data travels over the internet | No names, addresses, location, camera or microphone are collected. The topic name does not identify the household. Readings are stored only on the user's own phone, and can be cleared with one button. |
| Security: the prototype uses a free public broker, so someone who learns the topic could read data or send commands | public MQTT broker without a password | Commands are limited to "test" and "silence". Silence lasts only 2 minutes, never switches off the lights, and is cancelled if danger increases, so a stranger cannot disable the alarm. For a real deployment we would move to a private broker with a password and TLS encryption. |
| Safety: people may trust the device as if it were a certified alarm | low cost sensor, limited to 50 °C, heat only (no smoke sensor) | The dashboard and this document state clearly that it is an educational prototype and not a certified fire alarm. Thresholds are set conservatively. The local alarm does not depend on the internet. |
| Safety: false sense of security when the device is off | power cut or WiFi loss | The dashboard shows "Device offline" or "Sensor problem" instead of keeping the last SAFE state. |
| Safety during the demonstration | testing heat sources near cardboard | We test with a hair dryer or a cup of hot water, never an open flame inside the cardboard house. |
| Electrical safety | wiring | Powered only from 5 V USB, so there is no mains voltage in the model. |

## 8. Project evidence

* Wokwi simulation link: https://wokwi.com/projects/482887642013831169 Wokwi simulation validated before physical build
* Demonstration video: Link
* Commit history: see the GitHub "Commits" page of this repository.

## 9. Team

| # | Name | ID | Role |
|---|---|---|---|
| 1 | | | |
| 2 | | | |
| 3 | | | |
| 4 | | | |
| 5 | | | |

---
*FIREGUARD-SL is an educational prototype and must not replace certified smoke alarms, fire alarm systems or professional fire safety equipment.*
