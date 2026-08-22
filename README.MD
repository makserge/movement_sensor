# Movement Sensor

This project implements an intelligent, low-latency movement and tracking sensor built around an **ESP32-C3 SuperMini** development board running **ESPHome**. It combines an ambient light sensor (**BH1750**), a low-latency presence detector (**LD2410D**), and an advanced 24GHz multi-target tracking radar (**HLK-LD2454**) to drive a **5V LED strip** using an isolated **AQH3223** solid-state relay setup.

## Functionality and Automation Logic

* **Ambient Light Level Check:** The **BH1750** continually monitors room luminance.
* **Local Lighting Automation:** When the **LD2410D** registers presence AND room illuminance drops strictly **below 1.0 lux**, the ESP32-C3 switches the **AQH3223** state to **ON** instantly.
* **Safety Switch-Off Timer:** Once the **LD2410D** reports that presence has dropped, a virtualized **30-minute off-delay filter** activates. The 5V LED strip switches off only after 30 uninterrupted minutes of emptiness.
* **Advanced Target Tracking:** The **HLK-LD2454** continually streams real-time target metrics (ID, X/Y coordinates, and velocity) back to **Home Assistant** over a high-speed **256000 bps UART** connection.

## Wiring Scheme

An isolated **5V AC-DC power module** steps down household mains voltage to run the low-voltage electronics safely. The LED strip used in this project is a **low-power 5V strip**, meaning the **AQH3223** breaks the 5V DC line supplying the strip rather than switching hazardous high-voltage mains.

### Component Connections

* **Power Supply**
  * AC-DC Module **V+ (5V Out)** connected to ESP32 **5V / VIN**, **LD2410D VCC**, **HLK-LD2454 VCC**
  * AC-DC Module **V- (GND Out)** connected to ESP32 **GND**, **BH1750 GND**, **LD2410D GND**, **HLK-LD2454 GND**, **AQH3223 Pin 2**

* **BH1750 (Lux Sensor)**
  * **VCC** connected to ESP32 **3.3V**
  * **GND** connected to ESP32 **GND**
  * **SDA** connected to ESP32 **GPIO5**
  * **SCL** connected to ESP32 **GPIO6**

* **LD2410D (Presence Radar)**
  * **VCC** connected to **External 5V Rail**
  * **GND** connected to ESP32 **GND**
  * **OUT** connected to ESP32 **GPIO3**

* **HLK-LD2454 (Tracking Radar)**
  * **VCC** connected to **External 5V Rail**
  * **GND** connected to ESP32 **GND**
  * **TX** connected to ESP32 **GPIO20**
  * **RX** connected to ESP32 **GPIO7**

* **AQH3223 (Solid State Switch)**
  * **Pin 1 (Anode)** connected to ESP32 **GPIO4** through a **330 Ohm resistor**
  * **Pin 2 (Cathode)** connected to ESP32 **GND**
  * **Pin 6 & Pin 8 (Output Terminals)** placed in series with the Positive (**+5V**) wire leading from the AC-DC power supply to the **5V LED strip**

## Home Assistant Installation

1. **Add Project Files:** 
   Place your `movement-sensor.yaml` configuration file into your Home Assistant directory under `config/esphome/`.
   Create a new file named `ld2454.h` in that exact same `config/esphome/` directory and paste your custom C++ radar decoding script into it.

2. **Update WiFi Credentials:** 
   Open `movement-sensor.yaml` inside the ESPHome dashboard and replace the `YOUR_WIFI_SSID` and `YOUR_WIFI_PASSWORD` placeholders with your actual home network credentials.

3. **Initial Compile and Flash:** 
   Connect the ESP32-C3 SuperMini directly to your Home Assistant machine or your client computer using a USB-C data cable. 
   Click **Install** within the ESPHome dashboard and select **Plug into this computer** or the designated local COM port to run the initial compilation. 

4. **Integration and Updates:** 
   Once the initial flash finishes, Home Assistant will auto-discover the new device on your network. Proceed to the **Integrations** panel to approve it. All subsequent updates can be compiled and pushed over-the-air wirelessly.
