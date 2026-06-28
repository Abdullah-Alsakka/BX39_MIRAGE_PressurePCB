#include <Arduino.h>

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_err.h"

namespace {

constexpr uint32_t kPwmFrequencyHz = 1000;
constexpr ledc_mode_t kPwmSpeedMode = LEDC_LOW_SPEED_MODE;
constexpr ledc_timer_t kPwmTimer = LEDC_TIMER_0;
constexpr ledc_timer_bit_t kPwmResolution = LEDC_TIMER_10_BIT;
constexpr uint32_t kPwmMaxDuty = (1UL << 10) - 1;

struct Relay {
  const uint8_t commandNumber;
  const uint8_t headerPin;
  const gpio_num_t gpio;
  const char *label;
  bool energized;
  bool outputCapable;
};

struct DigitalOutput {
  const char *name;
  const gpio_num_t gpio;
  const char *label;
  bool active;
  bool outputCapable;
};

struct PwmOutput {
  const char *command;
  const char *alias;
  const gpio_num_t gpio;
  const ledc_channel_t channel;
  const char *label;
  uint8_t dutyPercent;
  bool outputCapable;
  bool configured;
};

Relay relays[] = {
    {1, 1, GPIO_NUM_46, "J4-1 / GPIO46", false, false},
    {2, 2, GPIO_NUM_48, "J4-2 / GPIO48", false, false},
    {3, 3, GPIO_NUM_1, "J4-3 / GPIO1", false, false},
    {4, 4, GPIO_NUM_2, "J4-4 / GPIO2", false, false},
};

DigitalOutput valve = {"valve", GPIO_NUM_9, "VALVE1 / J5 shutter valve MOSFET / GPIO9", false, false};

PwmOutput pwmOutputs[] = {
    {"pwm1", "compressor", GPIO_NUM_10, LEDC_CHANNEL_0, "PWM1 / J7 compressor MOSFET / GPIO10", 0, false, false},
    {"pwm2", "pump1", GPIO_NUM_47, LEDC_CHANNEL_1, "PWM2 / J3 vacuum pump 1 control / GPIO47", 0, false, false},
    {"pwm3", "pump2", GPIO_NUM_38, LEDC_CHANNEL_2, "PWM3 / J9 vacuum pump 2 control / GPIO38", 0, false, false},
};

String inputLine;

bool isOutputCapable(gpio_num_t pin) {
#ifdef GPIO_IS_VALID_OUTPUT_GPIO
  return GPIO_IS_VALID_OUTPUT_GPIO(pin);
#else
  return true;
#endif
}

Relay *findRelay(uint8_t commandNumber) {
  for (auto &relay : relays) {
    if (relay.commandNumber == commandNumber) {
      return &relay;
    }
  }
  return nullptr;
}

PwmOutput *findPwmOutput(const String &token) {
  for (auto &output : pwmOutputs) {
    if (token == output.command || token == output.alias) {
      return &output;
    }
  }
  return nullptr;
}

String tokenAt(const String &line, int index) {
  int tokenIndex = 0;
  int start = 0;

  while (start < static_cast<int>(line.length())) {
    while (start < static_cast<int>(line.length()) && isspace(line[start])) {
      start++;
    }

    if (start >= static_cast<int>(line.length())) {
      break;
    }

    int end = start;
    while (end < static_cast<int>(line.length()) && !isspace(line[end])) {
      end++;
    }

    if (tokenIndex == index) {
      return line.substring(start, end);
    }

    tokenIndex++;
    start = end + 1;
  }

  return "";
}

bool parseRelayNumber(const String &token, uint8_t &relayNumber) {
  if (token.length() == 0) {
    return false;
  }

  String value = token;
  value.replace("j4-", "");
  value.replace("relay", "");
  value.trim();

  char *end = nullptr;
  long parsed = strtol(value.c_str(), &end, 10);
  if (end == value.c_str() || *end != '\0' || parsed < 1 || parsed > 4) {
    return false;
  }

  relayNumber = static_cast<uint8_t>(parsed);
  return true;
}

bool parseRelayState(const String &token, bool &energized) {
  if (token == "on" || token == "high" || token == "enable" || token == "close") {
    energized = true;
    return true;
  }

  if (token == "off" || token == "low" || token == "disable" || token == "open") {
    energized = false;
    return true;
  }

  return false;
}

bool parseValveState(const String &token, bool &active) {
  if (token == "on" || token == "high" || token == "enable" || token == "open") {
    active = true;
    return true;
  }

  if (token == "off" || token == "low" || token == "disable" || token == "close" || token == "closed") {
    active = false;
    return true;
  }

  return false;
}

bool parsePwmDuty(const String &token, uint8_t &dutyPercent) {
  if (token == "on" || token == "high" || token == "enable") {
    dutyPercent = 100;
    return true;
  }

  if (token == "off" || token == "low" || token == "disable") {
    dutyPercent = 0;
    return true;
  }

  String value = token;
  value.replace("%", "");
  value.trim();

  char *end = nullptr;
  long parsed = strtol(value.c_str(), &end, 10);
  if (end == value.c_str() || *end != '\0' || parsed < 0 || parsed > 100) {
    return false;
  }

  dutyPercent = static_cast<uint8_t>(parsed);
  return true;
}

uint32_t percentToDuty(uint8_t dutyPercent) {
  return (static_cast<uint32_t>(dutyPercent) * kPwmMaxDuty) / 100;
}

void printHelp() {
  Serial.println();
  Serial.println("Pressure PCB manual output test");
  Serial.println("All outputs are active-high and boot OFF/LOW/0%.");
  Serial.println();
  Serial.println("Relay commands:");
  Serial.println("  status");
  Serial.println("  1 on        | 1 off");
  Serial.println("  relay 2 on  | relay 2 off");
  Serial.println("  j4 3 on     | j4 3 off");
  Serial.println("  all on      | all off       (relays only)");
  Serial.println("  pulse 4 1000                (relay only)");
  Serial.println();
  Serial.println("MOSFET and PWM commands:");
  Serial.println("  valve on        | valve off");
  Serial.println("  valve open      | valve close");
  Serial.println("  compressor 35   | compressor off");
  Serial.println("  pwm1 35         | pwm1 off     (same as compressor)");
  Serial.println("  pump1 50        | pwm2 50      (vacuum pump 1)");
  Serial.println("  pump2 50        | pwm3 50      (vacuum pump 2)");
  Serial.println("  outputs off                    (valve and all PWM outputs)");
  Serial.println("  stop                           (valve, PWM outputs, and relays off)");
  Serial.println();
}

void printStatus() {
  Serial.println("Relay status:");
  for (const auto &relay : relays) {
    Serial.printf("  Relay %u (%s): %s%s\n",
                  relay.commandNumber,
                  relay.label,
                  relay.energized ? "ON/HIGH" : "OFF/LOW",
                  relay.outputCapable ? "" : " [GPIO may not support output]");
  }

  Serial.println("Pressure PCB output status:");
  Serial.printf("  Valve (%s): %s%s\n",
                valve.label,
                valve.active ? "ON/HIGH" : "OFF/LOW",
                valve.outputCapable ? "" : " [GPIO may not support output]");

  for (const auto &output : pwmOutputs) {
    Serial.printf("  %s (%s): %u%% at %lu Hz%s%s\n",
                  output.command,
                  output.label,
                  output.dutyPercent,
                  static_cast<unsigned long>(kPwmFrequencyHz),
                  output.configured ? "" : " [PWM setup failed]",
                  output.outputCapable ? "" : " [GPIO may not support output]");
  }
}

esp_err_t applyRelayState(Relay &relay, bool energized) {
  const uint32_t level = energized ? 1U : 0U;
  esp_err_t err = gpio_set_level(relay.gpio, level);
  if (err == ESP_OK) {
    relay.energized = energized;
  }
  return err;
}

void setRelay(Relay &relay, bool energized) {
  if (!relay.outputCapable) {
    Serial.printf("WARNING: %s is not reported as an output-capable GPIO.\n", relay.label);
  }

  const esp_err_t err = applyRelayState(relay, energized);
  if (err == ESP_OK) {
    Serial.printf("Relay %u (%s) -> %s\n",
                  relay.commandNumber,
                  relay.label,
                  energized ? "ON/HIGH" : "OFF/LOW");
  } else {
    Serial.printf("ERROR: relay %u (%s) write failed: %s\n",
                  relay.commandNumber,
                  relay.label,
                  esp_err_to_name(err));
  }
}

void setAllRelays(bool energized) {
  for (auto &relay : relays) {
    setRelay(relay, energized);
  }
}

void setValve(bool active) {
  if (!valve.outputCapable) {
    Serial.printf("WARNING: %s is not reported as an output-capable GPIO.\n", valve.label);
  }

  const esp_err_t err = gpio_set_level(valve.gpio, active ? 1U : 0U);
  if (err == ESP_OK) {
    valve.active = active;
    Serial.printf("Valve (%s) -> %s\n", valve.label, active ? "ON/HIGH" : "OFF/LOW");
  } else {
    Serial.printf("ERROR: valve write failed: %s\n", esp_err_to_name(err));
  }
}

void setPwmDuty(PwmOutput &output, uint8_t dutyPercent) {
  if (!output.outputCapable) {
    Serial.printf("WARNING: %s is not reported as an output-capable GPIO.\n", output.label);
  }

  if (!output.configured) {
    Serial.printf("ERROR: %s was not configured successfully.\n", output.label);
    return;
  }

  const uint32_t duty = percentToDuty(dutyPercent);
  esp_err_t err = ledc_set_duty(kPwmSpeedMode, output.channel, duty);
  if (err == ESP_OK) {
    err = ledc_update_duty(kPwmSpeedMode, output.channel);
  }

  if (err == ESP_OK) {
    output.dutyPercent = dutyPercent;
    Serial.printf("%s (%s) -> %u%%\n", output.command, output.label, output.dutyPercent);
  } else {
    Serial.printf("ERROR: %s duty update failed: %s\n", output.label, esp_err_to_name(err));
  }
}

void setAllPwm(uint8_t dutyPercent) {
  for (auto &output : pwmOutputs) {
    setPwmDuty(output, dutyPercent);
  }
}

void setPressureOutputsOff() {
  setValve(false);
  setAllPwm(0);
}

void stopEverything() {
  setPressureOutputsOff();
  setAllRelays(false);
}

void handleRelayPulse(const String &line) {
  uint8_t relayNumber = 0;
  if (!parseRelayNumber(tokenAt(line, 1), relayNumber)) {
    Serial.println("Usage: pulse <relay 1-4> <milliseconds>");
    return;
  }

  char *end = nullptr;
  const String durationToken = tokenAt(line, 2);
  long durationMs = strtol(durationToken.c_str(), &end, 10);
  if (end == durationToken.c_str() || *end != '\0' || durationMs < 1 || durationMs > 60000) {
    Serial.println("Pulse duration must be 1..60000 ms.");
    return;
  }

  Relay *relay = findRelay(relayNumber);
  if (relay == nullptr) {
    Serial.println("Relay number must be 1..4.");
    return;
  }

  setRelay(*relay, true);
  delay(static_cast<uint32_t>(durationMs));
  setRelay(*relay, false);
  printStatus();
}

void handleCommand(String line) {
  line.trim();
  line.toLowerCase();

  if (line.length() == 0) {
    return;
  }

  const String first = tokenAt(line, 0);
  const String second = tokenAt(line, 1);
  const String third = tokenAt(line, 2);

  if (first == "help" || first == "h" || first == "?") {
    printHelp();
    return;
  }

  if (first == "status" || first == "s") {
    printStatus();
    return;
  }

  if (first == "pulse") {
    handleRelayPulse(line);
    return;
  }

  if (first == "stop" || first == "safe" || first == "emergency") {
    stopEverything();
    printStatus();
    return;
  }

  if (first == "outputs" && second == "off") {
    setPressureOutputsOff();
    printStatus();
    return;
  }

  if (first == "all") {
    bool energized = false;
    if (second == "relays" && parseRelayState(third, energized)) {
      setAllRelays(energized);
      printStatus();
      return;
    }

    if (!parseRelayState(second, energized)) {
      Serial.println("Usage: all on | all off | all relays on | all relays off");
      return;
    }

    setAllRelays(energized);
    printStatus();
    return;
  }

  if (first == "relays") {
    bool energized = false;
    if (parseRelayState(second, energized)) {
      setAllRelays(energized);
      printStatus();
      return;
    }

    Serial.println("Usage: relays on | relays off");
    return;
  }

  if (first == "valve" || first == "valve1") {
    bool active = false;
    if (!parseValveState(second, active)) {
      Serial.println("Usage: valve on | valve off | valve open | valve close");
      return;
    }

    setValve(active);
    printStatus();
    return;
  }

  PwmOutput *pwmOutput = findPwmOutput(first);
  if (pwmOutput != nullptr) {
    uint8_t dutyPercent = 0;
    if (!parsePwmDuty(second, dutyPercent)) {
      Serial.println("Usage: pwm1|compressor|pump1|pump2 <0-100|on|off>");
      return;
    }

    setPwmDuty(*pwmOutput, dutyPercent);
    printStatus();
    return;
  }

  uint8_t relayNumber = 0;
  bool energized = false;

  if (parseRelayNumber(first, relayNumber) && parseRelayState(second, energized)) {
    Relay *relay = findRelay(relayNumber);
    setRelay(*relay, energized);
    printStatus();
    return;
  }

  if ((first == "relay" || first == "j4") && parseRelayNumber(second, relayNumber) &&
      parseRelayState(third, energized)) {
    Relay *relay = findRelay(relayNumber);
    setRelay(*relay, energized);
    printStatus();
    return;
  }

  Serial.print("Unknown command: ");
  Serial.println(line);
  Serial.println("Type 'help' for commands.");
}

void initializeRelays() {
  for (auto &relay : relays) {
    relay.outputCapable = isOutputCapable(relay.gpio);

    gpio_reset_pin(relay.gpio);
    gpio_set_level(relay.gpio, 0);
    const esp_err_t directionResult = gpio_set_direction(relay.gpio, GPIO_MODE_OUTPUT);
    relay.energized = false;

    if (directionResult != ESP_OK) {
      Serial.printf("WARNING: %s direction setup failed: %s\n",
                    relay.label,
                    esp_err_to_name(directionResult));
    }

    if (!relay.outputCapable) {
      Serial.printf("WARNING: %s may be input-only on this ESP32 variant.\n", relay.label);
    }
  }
}

void initializeValve() {
  valve.outputCapable = isOutputCapable(valve.gpio);

  gpio_reset_pin(valve.gpio);
  gpio_set_level(valve.gpio, 0);
  const esp_err_t directionResult = gpio_set_direction(valve.gpio, GPIO_MODE_OUTPUT);
  valve.active = false;

  if (directionResult != ESP_OK) {
    Serial.printf("WARNING: %s direction setup failed: %s\n",
                  valve.label,
                  esp_err_to_name(directionResult));
  }

  if (!valve.outputCapable) {
    Serial.printf("WARNING: %s may be input-only on this ESP32 variant.\n", valve.label);
  }
}

void initializePwmOutputs() {
  ledc_timer_config_t timerConfig = {};
  timerConfig.speed_mode = kPwmSpeedMode;
  timerConfig.duty_resolution = kPwmResolution;
  timerConfig.timer_num = kPwmTimer;
  timerConfig.freq_hz = kPwmFrequencyHz;
  timerConfig.clk_cfg = LEDC_AUTO_CLK;

  const esp_err_t timerResult = ledc_timer_config(&timerConfig);
  if (timerResult != ESP_OK) {
    Serial.printf("ERROR: LEDC timer setup failed: %s\n", esp_err_to_name(timerResult));
  }

  for (auto &output : pwmOutputs) {
    output.outputCapable = isOutputCapable(output.gpio);
    output.dutyPercent = 0;
    output.configured = false;

    gpio_reset_pin(output.gpio);
    gpio_set_level(output.gpio, 0);

    ledc_channel_config_t channelConfig = {};
    channelConfig.gpio_num = static_cast<int>(output.gpio);
    channelConfig.speed_mode = kPwmSpeedMode;
    channelConfig.channel = output.channel;
    channelConfig.intr_type = LEDC_INTR_DISABLE;
    channelConfig.timer_sel = kPwmTimer;
    channelConfig.duty = 0;
    channelConfig.hpoint = 0;

    const esp_err_t channelResult = ledc_channel_config(&channelConfig);
    output.configured = channelResult == ESP_OK;

    if (channelResult != ESP_OK) {
      Serial.printf("WARNING: %s PWM setup failed: %s\n",
                    output.label,
                    esp_err_to_name(channelResult));
    }

    if (!output.outputCapable) {
      Serial.printf("WARNING: %s may be input-only on this ESP32 variant.\n", output.label);
    }
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(1500);

  initializeRelays();
  initializeValve();
  initializePwmOutputs();
  printHelp();
  printStatus();
  Serial.print("> ");
}

void loop() {
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());

    if (c == '\r') {
      continue;
    }

    if (c == '\n') {
      Serial.println();
      handleCommand(inputLine);
      inputLine = "";
      Serial.print("> ");
      continue;
    }

    if (c == '\b' || c == 127) {
      if (inputLine.length() > 0) {
        inputLine.remove(inputLine.length() - 1);
        Serial.print("\b \b");
      }
      continue;
    }

    if (isPrintable(c) && inputLine.length() < 96) {
      inputLine += c;
      Serial.print(c);
    }
  }
}
