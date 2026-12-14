"""Wire and memory limits for the ESP32 receiver and its sender."""
COMMAND_ORIGIN = 0x230000
COMMAND_LIMIT = 28 * 1024
# A frame plus CRC must fit the polled 128-byte UART FIFO.
BLOCK_SIZE = 120
