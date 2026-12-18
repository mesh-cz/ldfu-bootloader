// LDFU radio wiring: ProMicro nRF52840 (Faketec) + E22-900M22S (pins as in the MeshCore promicro variant).
#define LDFU_BOARD_ID         5
#define SX1262_CS_PIN         _PINNUM(1, 13)
#define SX1262_RESET_PIN      _PINNUM(0, 9)
#define SX1262_BUSY_PIN       _PINNUM(0, 29)
#define SX1262_DIO1_PIN       _PINNUM(0, 10)
#define SX1262_SCK_PIN        _PINNUM(1, 11)
#define SX1262_MOSI_PIN       _PINNUM(1, 15)
#define SX1262_MISO_PIN       _PINNUM(0, 2)
#define SX1262_POWER_EN_PIN   _PINNUM(0, 13)
#define SX1262_RXEN_PIN       _PINNUM(0, 17)   // RF switch RX enable
