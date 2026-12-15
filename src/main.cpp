#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include "AudioTools.h"
#include "AudioTools/AudioLibs/AudioBoardStream.h"
#include "AudioTools/AudioCodecs/CodecMP3Helix.h"
#include "BluetoothA2DPSink.h"
#include "freertos/semphr.h"
#include <atomic>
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

class AnnouncementOutput : public AudioOutput {
 public:
  void setAudioInfo(AudioInfo info) override {
    format_ok = info.sample_rate == 44100 && info.channels == 2 &&
                info.bits_per_sample == 16;
    if (!format_ok) {
      Serial.println("ERROR: Announcement must be 44.1 kHz, stereo, 16-bit audio");
      failed = true;
    }
  }

  size_t write(const uint8_t* data, size_t len) override {
    if (!format_ok) return 0;
    size_t written = kit.write(data, len);
    if (written != len) failed = true;
    bytes_written += written;
    return written;
  }

  bool failed = false;
  size_t bytes_written = 0;

 private:
  bool format_ok = false;
};

I2SCodecConfig audio_cfg;

enum class Announcement : uint8_t { None, Connect, Disconnect };
std::atomic<Announcement> pending_announcement{Announcement::None};
std::atomic<bool> bluetooth_connected{false};
bool announcements_enabled = false;

bool beginSD() {
  if (SD.begin(PIN_AUDIO_KIT_SD_CARD_CS)) return true;
  // A software reset does not power-cycle the card; a second attempt recovers it.
  SD.end();
  delay(100);
  return SD.begin(PIN_AUDIO_KIT_SD_CARD_CS);
}

// Announcements are optional: enable them only if the SD card has at least one
// announcement file at startup.
void detectAnnouncements() {
  if (!beginSD()) {
    Serial.println("No SD card found; announcements disabled");
    return;
  }
  announcements_enabled = SD.exists("/poweron.mp3") ||
                          SD.exists("/connect.mp3") ||
                          SD.exists("/disconnect.mp3");
  SD.end();
  Serial.println(announcements_enabled
                     ? "SD card announcements enabled"
                     : "No announcement files on SD card; announcements disabled");
}

// Plays an MP3 from the SD card root. Callers after setup() must hold audio_mutex.
void playAnnouncement(const char* path) {
  if (!announcements_enabled) return;
  const I2SCodecConfig& cfg = audio_cfg;
  // Without PSRAM the MP3 decoder needs ~40 KB of internal RAM; running out
  // hangs the decoder or crashes the Bluetooth stack.
  constexpr uint32_t min_free_heap_without_psram = 60000;
  if (!psramFound() && ESP.getFreeHeap() < min_free_heap_without_psram) {
    Serial.printf("ERROR: Not enough memory (%u bytes free, no PSRAM); skipping %s\n",
                  (unsigned)ESP.getFreeHeap(), path);
    return;
  }
  if (!beginSD()) {
    Serial.printf("ERROR: SD card initialization failed; skipping %s\n", path);
    return;
  }

  File file = SD.open(path, FILE_READ);
  if (!file || file.isDirectory()) {
    Serial.printf("ERROR: Cannot open %s; skipping announcement\n", path);
    SD.end();
    return;
  }

  // Bluetooth may have switched the codec to another sample rate.
  AudioInfo previous_info = kit.audioInfo();
  AudioInfo announcement_info(44100, 2, 16);
  bool restore_info = !(previous_info == announcement_info);
  if (restore_info) kit.setAudioInfo(announcement_info);

  AnnouncementOutput output;
  MP3DecoderHelix mp3;
  EncodedAudioStream decoder(&output, &mp3);
  if (!decoder.begin() || !mp3.driver() || !*mp3.driver()) {
    Serial.println("ERROR: MP3 decoder initialization failed");
    file.close();
    SD.end();
    if (restore_info) kit.setAudioInfo(previous_info);
    return;
  }

  Serial.printf("Playing %s\n", path);
  uint8_t buffer[512];
  bool success = true;
  size_t remaining = file.size();
  while (remaining > 0) {
    size_t count = file.read(buffer, sizeof(buffer));
    if (count == 0 || decoder.write(buffer, count) != count) {
      Serial.printf("ERROR: Failed to read or decode %s\n", path);
      success = false;
      break;
    }
    remaining -= count;
    if (output.failed) {
      success = false;
      break;
    }
  }
  decoder.end();
  file.close();
  SD.end();

  if (output.failed || output.bytes_written == 0) {
    Serial.println("ERROR: Announcement could not be decoded or played completely");
    success = false;
  }

  // Fill and drain the output DMA buffers before Bluetooth can write to them.
  uint8_t silence[512] = {};
  size_t dma_bytes = cfg.buffer_count * cfg.buffer_size * cfg.channels *
                     (cfg.bits_per_sample / 8);
  size_t silence_remaining = dma_bytes;
  while (output.bytes_written > 0 && silence_remaining > 0) {
    size_t count = min(silence_remaining, sizeof(silence));
    if (kit.write(silence, count) != count) {
      Serial.println("ERROR: Failed to drain startup audio");
      success = false;
      break;
    }
    silence_remaining -= count;
  }
  if (output.bytes_written > 0) {
    delay((cfg.buffer_count * cfg.buffer_size * 1000UL + cfg.sample_rate - 1) /
          cfg.sample_rate);
  }
  if (restore_info) kit.setAudioInfo(previous_info);
  if (success) Serial.printf("Announcement %s finished\n", path);
}

void playPendingAnnouncement() {
  Announcement announcement = pending_announcement.exchange(Announcement::None);
  if (announcement == Announcement::None || !announcements_enabled) return;
  xSemaphoreTake(audio_mutex, portMAX_DELAY);
  playAnnouncement(announcement == Announcement::Connect ? "/connect.mp3"
                                                         : "/disconnect.mp3");
#if AUTO_SWITCH
  // Speaker sound picked up by the line input must not trigger AUX.
  source_selector.restartSettle(millis());
#endif
  xSemaphoreGive(audio_mutex);
}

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
#endif

void onBluetoothConnectionState(esp_a2d_connection_state_t state, void*) {
  if (state == ESP_A2D_CONNECTION_STATE_CONNECTED) {
    bluetooth_connected = true;
    pending_announcement = Announcement::Connect;
  } else if (state == ESP_A2D_CONNECTION_STATE_DISCONNECTED) {
    // Failed reconnect attempts also report DISCONNECTED; only announce real drops.
    if (bluetooth_connected.exchange(false)) {
      pending_announcement = Announcement::Disconnect;
    }
#if AUTO_SWITCH
    setBluetoothPlaying(false);
#endif
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=== Starting AudioKit Bluetooth / AUX ===");
  Serial.printf("PSRAM: %u bytes\n", (unsigned)ESP.getPsramSize());

  AudioToolsLogger.begin(Serial, AudioToolsLogLevel::Info);
  audio_mutex = xSemaphoreCreateMutex();
  if (audio_mutex == nullptr) {
    Serial.println("ERROR: Failed to create audio mutex");
    while (true) delay(1000);
  }

  auto cfg = kit.defaultConfig(RXTX_MODE);
  cfg.sd_active = true;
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

  audio_cfg = cfg;
  detectAnnouncements();
  playAnnouncement("/poweron.mp3");

#if AUTO_SWITCH
  a2dp_sink.set_on_audio_state_changed(onBluetoothAudioStarting);
  a2dp_sink.set_on_audio_state_changed_post(onBluetoothAudioStopped);
#endif
  a2dp_sink.set_on_connection_state_changed(onBluetoothConnectionState);
  a2dp_sink.start("OpenBoombox");
#if AUTO_SWITCH
  Serial.println("=== READY: Automatic source selection ===");
#else
  Serial.println("=== READY: Bluetooth selected; press KEY1 for AUX ===");
#endif
}

void loop() {
  playPendingAnnouncement();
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
  if (source_selector.useAux() && !aux_selected) {
    Serial.printf("AUX signal confirmed (level %u, threshold %u)\n",
                  (unsigned)source_selector.lastLevel(),
                  (unsigned)SourceSelector::aux_level_threshold);
  }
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
