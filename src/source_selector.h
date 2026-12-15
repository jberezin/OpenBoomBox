#pragma once

#include <stddef.h>
#include <stdint.h>

class SourceSelector {
 public:
  static constexpr uint32_t aux_start_ms = 100;
  // Consecutive loud windows required before AUX is selected (and unmuted).
  static constexpr uint32_t aux_confirm_windows = 5;
  static constexpr uint32_t aux_silence_ms = 3000;
  static constexpr uint32_t aux_level_threshold = 400;
  static constexpr uint32_t aux_resume_delay_ms = 200;
  // Ignores codec power-up transients and stale ADC buffer data at startup.
  static constexpr uint32_t aux_startup_settle_ms = 1000;

  void setBluetoothPlaying(bool playing, uint32_t now) {
    if (playing == bluetooth_playing_) return;
    bluetooth_playing_ = playing;
    aux_active_ = false;
    loud_windows_ = 0;
    window_started_ = false;
    window_level_ = 0;
    window_samples_ = 0;
    if (!playing) {
      aux_resuming_ = true;
      bluetooth_stopped_at_ = now;
    }
  }

  bool shouldMonitorAux() const { return !bluetooth_playing_; }

  // Ignores AUX input for another settle period, e.g. after an announcement.
  void restartSettle(uint32_t now) {
    settle_started_ = true;
    settled_ = false;
    settle_since_ = now;
    loud_windows_ = 0;
    window_started_ = false;
    window_level_ = 0;
    window_samples_ = 0;
    if (aux_active_) last_signal_ = now;
  }

  void updateAux(const int16_t* samples, size_t count, uint32_t now) {
    if (bluetooth_playing_) return;
    if (!settle_started_) {
      settle_started_ = true;
      settle_since_ = now;
    }
    if (!settled_) {
      if (now - settle_since_ < aux_startup_settle_ms) return;
      settled_ = true;
    }
    if (aux_resuming_) {
      if (now - bluetooth_stopped_at_ < aux_resume_delay_ms) return;
      aux_resuming_ = false;
    }
    if (!window_started_) {
      window_started_ = true;
      window_since_ = now;
    }
    for (size_t i = 0; i < count; ++i) {
      int32_t sample = samples[i];
      window_level_ += sample < 0 ? -sample : sample;
    }
    window_samples_ += count;

    if (now - window_since_ >= aux_start_ms) {
      last_level_ = window_samples_ > 0
                        ? static_cast<uint32_t>(window_level_ / window_samples_)
                        : 0;
      if (last_level_ < aux_level_threshold) {
        loud_windows_ = 0;
      } else if (aux_active_) {
        last_signal_ = now;
      } else if (++loud_windows_ >= aux_confirm_windows) {
        aux_active_ = true;
        loud_windows_ = 0;
        last_signal_ = now;
      }
      window_since_ = now;
      window_level_ = 0;
      window_samples_ = 0;
    }
    if (aux_active_ && now - last_signal_ >= aux_silence_ms) {
      aux_active_ = false;
    }
  }

  bool useAux() const { return aux_active_ && !bluetooth_playing_; }

  // Average absolute sample level of the most recent detection window.
  uint32_t lastLevel() const { return last_level_; }

 private:
  bool bluetooth_playing_ = false;
  bool aux_active_ = false;
  bool aux_resuming_ = false;
  bool window_started_ = false;
  bool settle_started_ = false;
  bool settled_ = false;
  uint32_t settle_since_ = 0;
  uint32_t bluetooth_stopped_at_ = 0;
  uint32_t window_since_ = 0;
  uint32_t last_signal_ = 0;
  uint32_t last_level_ = 0;
  uint32_t loud_windows_ = 0;
  uint64_t window_level_ = 0;
  size_t window_samples_ = 0;
};
