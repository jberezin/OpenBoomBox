#include <Arduino.h>
#include "AudioTools.h"
#include "AudioTools/AudioLibs/AudioBoardStream.h"
#include "BluetoothA2DPSink.h"
#include "freertos/semphr.h"
// Automatic source switching between Bluetooth and AUX (optional)
#ifndef AUTO_SWITCH
#define AUTO_SWITCH 1
#endif

#if AUTO_SWITCH
#include "source_selector.h"
SourceSelector source_selector;
#endif

AudioBoardStream kit(AudioKitEs8388V1);
SemaphoreHandle_t audio_mutex = nullptr;
bool aux_selected = false;

class BluetoothOutput : public AudioOutput {
 public:
  size_t write(const uint8_t* data, size_t len) override {
    xSemaphoreTake(audio_mutex, portMAX_DELAY);
    size_t written = aux_selected ? len : kit.write(data, len);
    xSemaphoreGive(audio_mutex);
    return written;
  }

  void setAudioInfo(AudioInfo info) override {
    xSemaphoreTake(audio_mutex, portMAX_DELAY);
    kit.setAudioInfo(info);
    AudioOutput::setAudioInfo(info);
    xSemaphoreGive(audio_mutex);
  }
};

BluetoothOutput bluetooth_output;
BluetoothA2DPSink a2dp_sink(bluetooth_output);

// Called with audio_mutex held so Bluetooth and AUX cannot write concurrently.
void selectAux(bool selected) {
  if (selected == aux_selected) return;
  aux_selected = selected;
  kit.driver()->flush();
  kit.digitalWrite(kit.pinLed(0), selected ? LOW : HIGH);
  Serial.println(selected ? "Source: AUX" : "Source: Bluetooth");
}

#if AUTO_SWITCH
void setBluetoothPlaying(bool playing) {
  xSemaphoreTake(audio_mutex, portMAX_DELAY);
  source_selector.setBluetoothPlaying(playing, millis());
  selectAux(source_selector.useAux());
  xSemaphoreGive(audio_mutex);
}

void onBluetoothAudioStarting(esp_a2d_audio_state_t state, void*) {
  if (state == ESP_A2D_AUDIO_STATE_STARTED) setBluetoothPlaying(true);
}

void onBluetoothAudioStopped(esp_a2d_audio_state_t state, void*) {
  if (state != ESP_A2D_AUDIO_STATE_STARTED) setBluetoothPlaying(false);
}

void onBluetoothConnectionState(esp_a2d_connection_state_t state, void*) {
  if (state == ESP_A2D_CONNECTION_STATE_DISCONNECTED) {
    setBluetoothPlaying(false);
  }
}
#endif

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=== Starting AudioKit Bluetooth / AUX ===");

  AudioToolsLogger.begin(Serial, AudioToolsLogLevel::Info);
  audio_mutex = xSemaphoreCreateMutex();
  if (audio_mutex == nullptr) {
    Serial.println("ERROR: Failed to create audio mutex");
    while (true) delay(1000);
  }

  auto cfg = kit.defaultConfig(RXTX_MODE);
  cfg.sd_active = false;
  cfg.input_device = ADC_INPUT_LINE2;
  cfg.sample_rate = 44100;
  cfg.channels = 2;
  cfg.bits_per_sample = 16;

  if (!kit.begin(cfg)) {
    Serial.println("ERROR: kit.begin() failed!");
    while (true) delay(1000);
  }

  if (kit.pinLed(0) == GPIO_NONE) {
    Serial.println("ERROR: AudioKit LED pin is not configured");
    while (true) delay(1000);
  }
  kit.digitalWrite(kit.pinLed(0), HIGH);

  if (!kit.setVolume(0.75f) || !kit.setInputVolume(0.0f)) {
    Serial.println("ERROR: Failed to configure codec volume");
    while (true) delay(1000);
  }

#if AUTO_SWITCH
  a2dp_sink.set_on_audio_state_changed(onBluetoothAudioStarting);
  a2dp_sink.set_on_audio_state_changed_post(onBluetoothAudioStopped);
  a2dp_sink.set_on_connection_state_changed(onBluetoothConnectionState);
#endif
  a2dp_sink.start("OpenBoombox");
#if AUTO_SWITCH
  Serial.println("=== READY: Automatic source selection ===");
#else
  Serial.println("=== READY: Bluetooth selected; press KEY1 for AUX ===");
#endif
}

void loop() {
#if !AUTO_SWITCH
  constexpr unsigned long debounce_ms = 40;
  static bool last_reading = false;
  static bool button_pressed = false;
  static unsigned long changed_at = 0;
  bool reading = kit.board().isKeyPressed(1);
  unsigned long now = millis();

  if (reading != last_reading) {
    last_reading = reading;
    changed_at = now;
  }
  if (reading != button_pressed && now - changed_at >= debounce_ms) {
    button_pressed = reading;
    if (button_pressed) {
      xSemaphoreTake(audio_mutex, portMAX_DELAY);
      selectAux(!aux_selected);
      xSemaphoreGive(audio_mutex);
    }
  }

  if (!aux_selected) {
    delay(5);
    return;
  }
#endif

  int16_t buffer[256];
  xSemaphoreTake(audio_mutex, portMAX_DELAY);
#if AUTO_SWITCH
  if (!source_selector.shouldMonitorAux()) {
    xSemaphoreGive(audio_mutex);
    delay(20);
    return;
  }
#endif
  size_t count = kit.readBytes(reinterpret_cast<uint8_t*>(buffer), sizeof(buffer));
#if AUTO_SWITCH
  source_selector.updateAux(buffer, count / sizeof(buffer[0]), millis());
  selectAux(source_selector.useAux());
#endif
  if (aux_selected && count > 0 &&
      kit.write(reinterpret_cast<const uint8_t*>(buffer), count) != count) {
    Serial.println("ERROR: Failed to write all AUX audio");
  }
  xSemaphoreGive(audio_mutex);
  if (count == 0) {
    Serial.println("ERROR: Failed to read AUX audio");
    delay(100);
  }
}
