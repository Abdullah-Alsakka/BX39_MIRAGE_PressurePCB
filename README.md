# Pressure PCB Manual Output Test

Interactive serial test firmware for the Pressure PCB Arduino Nano ESP32.

All relay, MOSFET, and PWM outputs are active-high and default to LOW/OFF/0% at boot.

## Relay Map

| Command relay | Pressure PCB header | ESP32-S3 GPIO |
| --- | --- | --- |
| 1 | J4 pin 1 | GPIO46 |
| 2 | J4 pin 2 | GPIO48 |
| 3 | J4 pin 3 | GPIO1 |
| 4 | J4 pin 4 | GPIO2 |

## Pressure PCB Output Map

| Command | Schematic net | Connector | ESP32-S3 GPIO |
| --- | --- | --- | --- |
| `valve` | VALVE1 | J5 shutter valve MOSFET | GPIO9 |
| `compressor` / `pwm1` | PWM1 | J7 compressor MOSFET | GPIO10 |
| `pump1` / `pwm2` | PWM2 | J3 vacuum pump 1 control | GPIO47 |
| `pump2` / `pwm3` | PWM3 | J9 vacuum pump 2 control | GPIO38 |

PWM outputs run at 1 kHz. Duty cycle changes are applied immediately.

## Commands

```text
help
status
1 on
1 off
relay 2 on
j4 3 off
all off
all on
pulse 4 1000
valve on
valve off
valve open
valve close
compressor 50
pwm1 off
pump1 75
pump2 25
outputs off
stop
```

`on`, `high`, `enable`, and `close` energize a relay.
`off`, `low`, `disable`, and `open` de-energize a relay.

For the valve, `open` means active-high/on and `close` means low/off.
For PWM outputs, use a duty cycle from `0` to `100`, or use `on` for `100%` and `off` for `0%`.
