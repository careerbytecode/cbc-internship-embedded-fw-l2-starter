# Final project: A cold room data logger

Build Arduino firmware that reads a CRC-checked I2C sensor and a flow meter by interrupt, keeps its settings in EEPROM, takes serial commands, restarts itself with the watchdog and sends binary frames a gateway decodes, proved by 12 laptop tests and a shared Wokwi circuit.

## Rubric
- project/logger/logger.ino + logic.h
- 12 passing logic tests
- Gateway decodes every frame
- Wokwi diagram.json + link
- README with the pin table
