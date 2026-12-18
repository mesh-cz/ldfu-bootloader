// LDFU radio wiring: AlbaMesh nRF E22P (ProMicro + EBYTE E22P-868M30S, PA ~30 dBm).
// EN is hard-wired to 3.3 V; P0.17 is not driven (as in the MeshCore variant). The E22P has its own step-up
// from the battery: P0.13 (the ProMicro 3.3 V output, only the RTC and INA here) is not driven either.
#define LDFU_BOARD_ID         7
#define SX1262_CS_PIN         _PINNUM(1, 13)
#define SX1262_RESET_PIN      _PINNUM(0, 9)
#define SX1262_BUSY_PIN       _PINNUM(0, 29)
#define SX1262_DIO1_PIN       _PINNUM(0, 10)
#define SX1262_SCK_PIN        _PINNUM(1, 11)
#define SX1262_MOSI_PIN       _PINNUM(1, 15)
#define SX1262_MISO_PIN       _PINNUM(0, 2)
#define LDFU_TX_POWER_DBM     5                // E22P PA: SX1262 drive like LORA_TX_POWER=5
