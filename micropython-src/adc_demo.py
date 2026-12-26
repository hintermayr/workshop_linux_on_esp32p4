# adc_demo.py -- ESP32-P4 ADC über MicroPython machine.ADC
# ADC1-Kanaele liegen auf GPIO 16..23 (Kanal 0..7).
# Auf dem REPL:  import adc_demo   ODER als main.py beim Boot.
from machine import ADC, Pin
import time

PIN = 16                      # ADC1_CH0 ; frei waehlbar 16..23
adc = ADC(Pin(PIN))
adc.atten(ADC.ATTN_11DB)      # voller Messbereich ~0..3.3 V
adc.width(ADC.WIDTH_12BIT)    # 0..4095 roh

print("ESP32-P4 ADC an GPIO%d -- Strg-C zum Beenden" % PIN)
while True:
    raw = adc.read()          # 0..4095
    u16 = adc.read_u16()      # 0..65535 (normiert)
    uv  = adc.read_uv()       # Mikrovolt (kalibriert, falls eFuse-Daten da)
    print("roh=%4d  u16=%5d  U=%6.3f V" % (raw, u16, uv / 1_000_000))
    time.sleep_ms(500)
