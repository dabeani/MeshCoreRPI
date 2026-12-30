// Receive-only check of the SX1262 driver: never transmits.
//
// Runs the driver the way the firmware does (recvRaw() + loop() every 4 ms) and prints the noise
// floor once a second. A healthy receiver stays at one level. A latched AGC shows as a jump of
// 20 dB or more that does not go away.
//
// Stop the companion/repeater service first. From the repository root, with the PlatformIO
// libraries already downloaded by a normal build:
//
//   L=.pio/libdeps/RaspberryPiMC_native_companion
//   g++ -std=c++17 -O2 -Ihost/rpi_native_cli/include -Ihost/rpi_native_cli/src -Isrc -I$L/Crypto \
//     host/rpi_native_cli/tools/rx_level_test.cpp host/rpi_native_cli/src/SX1262LinuxRadio.cpp -o rx_level_test
//   sudo RPI_FREQ_HZ=869618000 RPI_BW_HZ=62500 RPI_RXEN_PIN=12 RPI_TXEN_PIN=13 ./rx_level_test 60
//
// Second argument "after-tx": put the RF switch in the state it has after a transmission.
#include "SX1262LinuxRadio.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

static int env(const char* name, int fallback) {
  const char* v = std::getenv(name);
  return v != nullptr && *v != '\0' ? std::atoi(v) : fallback;
}

int main(int argc, char** argv) {
  const int seconds = argc > 1 ? std::atoi(argv[1]) : 60;

  LinuxRadioConfig cfg;
  cfg.spi_speed_hz = env("RPI_SPI_SPEED_HZ", 1000000);
  cfg.cs_pin = env("RPI_CS_PIN", 21);
  cfg.reset_pin = env("RPI_RESET_PIN", 18);
  cfg.busy_pin = env("RPI_BUSY_PIN", 20);
  cfg.irq_pin = env("RPI_IRQ_PIN", 16);
  cfg.txen_pin = env("RPI_TXEN_PIN", -1);
  cfg.rxen_pin = env("RPI_RXEN_PIN", -1);
  cfg.use_dio3_tcxo = env("RPI_USE_TCXO", 1) != 0;
  cfg.use_dio2_rf_switch = env("RPI_USE_DIO2_RF", 0) != 0;
  cfg.frequency_hz = env("RPI_FREQ_HZ", 869618000);
  cfg.bandwidth_hz = env("RPI_BW_HZ", 62500);
  cfg.spreading_factor = env("RPI_SF", 8);
  cfg.coding_rate = env("RPI_CR", 8);
  cfg.tx_power_dbm = -9;

  SX1262LinuxRadio radio(cfg);
  radio.begin();
  if (argc > 2 && std::strcmp(argv[2], "after-tx") == 0) {
    radio.onSendFinished();
  }

  std::vector<int> levels;
  int packets = 0;
  uint8_t buf[256];
  const auto start = std::chrono::steady_clock::now();
  for (int s = 1; s <= seconds; s++) {
    while (std::chrono::steady_clock::now() - start < std::chrono::seconds(s)) {
      const int len = radio.recvRaw(buf, sizeof(buf));
      if (len > 0) {
        packets++;
        std::printf("%4d s  packet len %d rssi %.0f snr %.1f\n", s, len, radio.getLastRSSI(), radio.getLastSNR());
      }
      radio.loop();
      std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
    levels.push_back(radio.getNoiseFloor());
    std::printf("%4d s  %d dBm\n", s, levels.back());
  }

  std::vector<int> sorted(levels);
  std::sort(sorted.begin(), sorted.end());
  const int quiet = sorted[sorted.size() / 10];
  const auto high = std::count_if(levels.begin(), levels.end(), [&](int v) { return v > quiet + 12; });
  std::printf("levels min %d median %d max %d dBm, %ld of %zu s more than 12 dB above the quiet level, "
              "packets %d, bad packets %u\n",
              sorted.front(), sorted[sorted.size() / 2], sorted.back(), static_cast<long>(high), levels.size(),
              packets, radio.getRecvErrorEvents());
  return 0;
}
