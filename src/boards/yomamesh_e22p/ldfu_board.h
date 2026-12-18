// LDFU radio wiring: YomaMesh (ProMicro + EBYTE E22P-868M30S, PA ~30 dBm).
#define LDFU_BOARD_ID         6
#define SX1262_CS_PIN         _PINNUM(1, 13)
#define SX1262_RESET_PIN      _PINNUM(0, 9)
#define SX1262_BUSY_PIN       _PINNUM(0, 29)
#define SX1262_DIO1_PIN       _PINNUM(0, 10)
#define SX1262_SCK_PIN        _PINNUM(1, 11)
#define SX1262_MOSI_PIN       _PINNUM(1, 15)
#define SX1262_MISO_PIN       _PINNUM(0, 2)
#define SX1262_POWER_EN_PIN   _PINNUM(0, 13)
#define SX1262_EN_PIN         _PINNUM(0, 17)   // E22P RXEN held high, as the MeshCore variant does (P_LORA_EN)
#define LDFU_TX_POWER_DBM     5                // E22P PA: SX1262 drive like LORA_TX_POWER=5
