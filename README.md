# electronics-project-work
arduino noise detector (right now this is just a prototype, testing proved ky037 sound detector to be inaccurate and unreliable, an alternative is to be found.)
this project is a compact, arduino basewd noise detector which can later be implemented into a wide range of educational or everyday projects.
real life application examples: Urban noise mapping, wildlife monitoring device, home monitoring devicce, places where a noise is a nuisance.
components: Arduino UNO, breadboard, 3LED's (red, yellow, green), 1k ohm resistors, ky-037 sound detector, 9v battery, wires.
ky037 -> Arduino Uno connections: A0 -> A0, + -> 5v, G -> GND.
LED -> Arduino UNO connections: cathode -> GND, anode -> 1k ohm resistor -> preferred digital pin (4, 3, 2 in my case).
code:

const int soundPin = A0;      // KY-037 AO connected to A0
const int greenLed = 4;       // Quiet Zone LED
const int yellowLed = 3;      // Moderate Zone LED
const int redLed = 2;         // Loud Zone LED

const int sampleWindow = 50;  // Sample window width in ms (50 ms = 20Hz)
unsigned int sample;

// Threshold values for the map indicators (Adjust these based on your serial readings)
const int QUIET_THRESHOLD = 6;   
const int LOUD_THRESHOLD = 80;  

void setup() {
  Serial.begin(9600);
  
  pinMode(soundPin, INPUT);
  pinMode(greenLed, OUTPUT);
  pinMode(yellowLed, OUTPUT);
  pinMode(redLed, OUTPUT);
  
  Serial.println("--- Arduino Soundmap System Active ---");
}

void loop() {
  unsigned long startMillis = millis(); // Start of sample window
  unsigned int peakToPeak = 0;          // Peak-to-peak amplitude level

  unsigned int signalMax = 0;
  unsigned int signalMin = 1024;

  // Collect data for 50 milliseconds to capture true audio wave peaks
  while (millis() - startMillis < sampleWindow) {
    sample = analogRead(soundPin);
    if (sample < 1024) {  
      if (sample > signalMax) {
        signalMax = sample;  
      }
      else if (sample < signalMin) {
        signalMin = sample;  
      }
    }
  }
  
  // Calculate amplitude (Volume Loudness value)
  peakToPeak = signalMax - signalMin;  
  
  // --- DETAILED SERIAL MONITOR OUTPUT ---
  Serial.print("Current Noise Value: ");
  Serial.print(peakToPeak); // This prints the raw numerical noise level
  
  // MAP VISUALIZATION & TEXT STATUS LOGIC
  if (peakToPeak < QUIET_THRESHOLD) {
    Serial.println(" | Zone: QUIET [Green LED On]");
    digitalWrite(greenLed, HIGH);
    digitalWrite(yellowLed, LOW);
    digitalWrite(redLed, LOW);
  } 
  else if (peakToPeak >= QUIET_THRESHOLD && peakToPeak < LOUD_THRESHOLD) {
    Serial.println(" | Zone: MODERATE [Yellow LED On]");
    digitalWrite(greenLed, LOW);
    digitalWrite(yellowLed, HIGH);
    digitalWrite(redLed, LOW);
  } 
  else {
    Serial.println(" | Zone: LOUD [Red LED On]");
    digitalWrite(greenLed, LOW);
    digitalWrite(yellowLed, LOW);
    digitalWrite(redLed, HIGH);
  }
  
  delay(300); // 300ms delay slows the text down so you can easily read the values
}
