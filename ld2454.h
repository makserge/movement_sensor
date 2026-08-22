#pragma once

#include "esphome.h"

class LD2454Component : public Component, public UARTDevice {
 public:
  // Expose the text sensor output to ESPHome's custom schema
  TextSensor *target_output = new TextSensor();

  LD2454Component(UARTComponent *parent) : UARTDevice(parent) {}

  void setup() override {
    // Setup routine if initial configurations are needed
  }

  void loop() override {
    // Read serial data bytes as they arrive from the sensor
    while (available()) {
      uint8_t byte;
      read_byte(&byte);
      process_incoming_byte(byte);
    }
  }

 protected:
  std::vector<uint8_t> buffer_;
  bool in_frame_ = false;

  void process_incoming_byte(uint8_t byte) {
    buffer_.push_back(byte);

    // HLK-LD2454 frame headers typically begin with a distinct multi-byte prefix
    // Checking for a generic data frame structure (e.g., matching standard 0xFA 0xFB)
    if (buffer_.size() >= 4) {
      if (buffer_[0] == 0xFA && buffer_[1] == 0xFB && buffer_[2] == 0xFC && buffer_[3] == 0xFD) {
        in_frame_ = true;
      } else if (!in_frame_) {
        // Drop old data if header alignment is incorrect
        buffer_.erase(buffer_.begin());
      }
    }

    // Checking for standard frame footers (e.g., 0x0A 0x0D or 0x04 0x03 0x02 0x01)
    // Most Hi-Link modules close coordinate data frames at fixed boundaries or markers
    if (in_frame_ && buffer_.size() >= 8) {
      size_t len = buffer_.size();
      if (buffer_[len - 4] == 0x04 && buffer_[len - 3] == 0x03 && buffer_[len - 2] == 0x02 && buffer_[len - 1] == 0x01) {
        parse_radar_frame(buffer_);
        buffer_.clear();
        in_frame_ = false;
      }
    }

    // Safety constraint to clear out-of-sync or corrupted streams
    if (buffer_.size() > 128) {
      buffer_.clear();
      in_frame_ = false;
    }
  }

  void parse_radar_frame(const std::vector<uint8_t> &frame) {
    if (frame.size() < 10) return;

    // Check payload data details (skipping headers/footers)
    // Targets on the LD2454 are generally parsed in 6-8 byte groupings per person tracking profile
    int active_targets = (frame.size() - 8) / 8; 
    if (active_targets <= 0) {
      target_output->publish_state("No Targets Tracked");
      return;
    }

    std::string summary = "Targets: " + std::to_string(active_targets) + " | ";

    for (int i = 0; i < active_targets && i < 3; i++) { // Process up to 3 targets max
      size_t offset = 4 + (i * 8); // Skip the 4-byte header block
      
      if (offset + 6 >= frame.size()) break;

      uint8_t id   = frame[offset];
      
      // X and Y positions are represented as signed 16-bit integers (expressed in millimeters)
      int16_t x_mm = (int16_t)(frame[offset + 1] | (frame[offset + 2] << 8));
      int16_t y_mm = (int16_t)(frame[offset + 3] | (frame[offset + 4] << 8));
      
      // Speed data expressed in cm/s
      int16_t speed = (int16_t)(frame[offset + 5] | (frame[offset + 6] << 8));

      float x_meters = x_mm / 1000.0f;
      float y_meters = y_mm / 1000.0f;

      char target_buf[64];
      snprintf(target_buf, sizeof(target_buf), "[T%d: X=%.2fm, Y=%.2fm, S=%dcm/s] ", id, x_meters, y_meters, speed);
      summary += target_buf;
    }

    // Send the compiled coordinates directly to Home Assistant as a string
    target_output->publish_state(summary);
  }
};
