// Target definition (Retro Console Hardware V2.1.0 - ESP32-S3-WROOM-1-N16R8)
#define RG_TARGET_NAME              "ASTRO-GO"
#define RG_PROJECT_NAME             "Astro-Go"
#define RG_PROJECT_WEBSITE          "https://github.com/Zoliex/astro-go"
#define RG_UPDATER_GITHUB_RELEASES  "https://api.github.com/repos/Zoliex/astro-go/releases?per_page=10"

// Storage (MicroSD CARD1 on dedicated SPI2_HOST)
#define RG_STORAGE_ROOT             "/sd"
#define RG_STORAGE_SDSPI_HOST       SPI2_HOST
#define RG_STORAGE_SDSPI_SPEED      SDMMC_FREQ_DEFAULT
// #define RG_STORAGE_SDMMC_HOST       SDMMC_HOST_SLOT_1
// #define RG_STORAGE_SDMMC_SPEED      SDMMC_FREQ_DEFAULT
// #define RG_STORAGE_FLASH_PARTITION  "vfs"

// Audio (PCM5102A I2S DAC -> PJ-392A Jack -> PAM8406 Class-D Stereo Amp)
#define RG_AUDIO_USE_INT_DAC        0   // 0 = Disable (ESP32-S3 has no internal DAC)
#define RG_AUDIO_USE_EXT_DAC        1   // 0 = Disable, 1 = Enable
#define RG_AUDIO_MAX_VOLUME         10  // Max digital output (%) at 100% UI (PAM8406@3.3V clips above ~7-10%; editable)
#define RG_AUDIO_VOL_DB_RANGE       36  // Perceptual log curve span in dB (5% UI = quiet whisper -> 100% = clean max)

// Video (HS280S030RX / C5329584 ST7789T3 240x320 on dedicated SPI3_HOST)
#define RG_SCREEN_DRIVER            0   // 0 = ILI9341/ST7789
#define RG_SCREEN_HOST              SPI3_HOST
#define RG_SCREEN_SPEED             SPI_MASTER_FREQ_40M
#define RG_SCREEN_SPI_MODE          3   // Required: FPC2 pin 14 (CS) is hardwired to GND
#define RG_SCREEN_BACKLIGHT         1
#define RG_SCREEN_WIDTH             320
#define RG_SCREEN_HEIGHT            240
#define RG_SCREEN_ROTATE            0
#define RG_SCREEN_VISIBLE_AREA      {0, 0, 0, 0}
#define RG_SCREEN_SAFE_AREA         {0, 0, 0, 0}
#define RG_SCREEN_INIT()                                                          \
    ILI9341_CMD(0x36, 0xA0);                 /* MADCTL: Landscape RGB (MY|MV) */  \
    ILI9341_CMD(0x3A, 0x55);                 /* COLMOD: 16-bit RGB565 */          \
    ILI9341_CMD(0xC6, 0x0A);                 /* FRCTRL2: 75Hz refresh rate */     \
    ILI9341_CMD(0x20);                       /* INVOFF: Display Inversion OFF */

// Input
// Analog resistor-ladder buttons (1k pullup to +3.3V_LOGIC; Btn1=1k->1.65V, Btn2=2.2k->2.27V, Both->1.344V)
// IO7 = ADC1_CH6 (UP_DOWN_BTNS), IO6 = ADC1_CH5 (LEFT_RIGHT_BTNS), IO4 = ADC1_CH3 (START_SELECT_BTNS)
#define RG_GAMEPAD_ADC_FILTER_WINDOW 200
#define RG_GAMEPAD_ADC_MAP {\
    {RG_KEY_UP,     ADC_UNIT_1, ADC_CHANNEL_6, ADC_ATTEN_DB_11, 1200, 2450},\
    {RG_KEY_DOWN,   ADC_UNIT_1, ADC_CHANNEL_6, ADC_ATTEN_DB_11, 2451, 3500},\
    {RG_KEY_LEFT,   ADC_UNIT_1, ADC_CHANNEL_5, ADC_ATTEN_DB_11, 1200, 2450},\
    {RG_KEY_RIGHT,  ADC_UNIT_1, ADC_CHANNEL_5, ADC_ATTEN_DB_11, 2451, 3500},\
    {RG_KEY_MENU,   ADC_UNIT_1, ADC_CHANNEL_3, ADC_ATTEN_DB_11, 1200, 1820},\
    {RG_KEY_START,  ADC_UNIT_1, ADC_CHANNEL_3, ADC_ATTEN_DB_11, 1821, 2450},\
    {RG_KEY_SELECT, ADC_UNIT_1, ADC_CHANNEL_3, ADC_ATTEN_DB_11, 2451, 3500},\
}

// Digital buttons (active LOW to GND with internal pull-up)
#define RG_GAMEPAD_GPIO_MAP {\
    {RG_KEY_A,        .num = GPIO_NUM_18, .pullup = 1, .level = 0},\
    {RG_KEY_B,        .num = GPIO_NUM_21, .pullup = 1, .level = 0},\
    {RG_KEY_X,        .num = GPIO_NUM_15, .pullup = 1, .level = 0},\
    {RG_KEY_Y,        .num = GPIO_NUM_5,  .pullup = 1, .level = 0},\
    {RG_KEY_L,        .num = GPIO_NUM_16, .pullup = 1, .level = 0},\
    {RG_KEY_R,        .num = GPIO_NUM_17, .pullup = 1, .level = 0},\
    {RG_KEY_VOL_UP,   .num = GPIO_NUM_2,  .pullup = 1, .level = 0},\
    {RG_KEY_VOL_DOWN, .num = GPIO_NUM_1,  .pullup = 1, .level = 0},\
}

// Virtual combos (START+SELECT also triggers RG_KEY_MENU directly via ADC1_CH3)
#define RG_GAMEPAD_VIRT_MAP {\
    {RG_KEY_MENU,   .src = RG_KEY_L | RG_KEY_R},\
    {RG_KEY_OPTION, .src = RG_KEY_VOL_UP | RG_KEY_VOL_DOWN},\
}

#define RG_RECOVERY_BTN             RG_KEY_SELECT

// Battery (STM32F103C8T6 I2C slave bridge reading MAX17048; see docs/STM32_I2C_PROTOCOL.md)
#define RG_BATTERY_DRIVER           3
#define RG_STM32_I2C_ADDR           0x42
#define RG_STM32_REG_INFO           0x00
#define RG_STM32_REG_BATTERY        0x01
#define RG_STM32_REG_CONTROL        0x02
#define RG_STM32_REG_ALERT_THRESH   0x03
#define RG_STM32_CMD_ACK_ALERT      0x01
#define RG_STM32_CMD_POWER_OFF      0xA5

// Haptic feedback (DRV2605L on shared I2C bus, EN tied to +5V)
#define RG_HAPTIC_DRIVER            1
#define RG_HAPTIC_DRV2605_ADDR      0x5A

// Status LED (none on V2.1.0 PCB)
// #define RG_GPIO_LED              GPIO_NUM_NC

// I2C Bus (ESP32-S3 <-> STM32F103C8T6 PB10/PB11 & DRV2605L haptic driver; 2.2k pullups on PCB)
#define RG_GPIO_I2C_SDA             GPIO_NUM_8
#define RG_GPIO_I2C_SCL             GPIO_NUM_9
#define RG_I2C_FREQ_HZ              100000

// SPI Display (dedicated SPI3_HOST; CS tied to GND on FPC2 pin 14)
#define RG_GPIO_LCD_MISO            GPIO_NUM_NC
#define RG_GPIO_LCD_MOSI            GPIO_NUM_12
#define RG_GPIO_LCD_CLK             GPIO_NUM_48
#define RG_GPIO_LCD_CS              GPIO_NUM_NC
#define RG_GPIO_LCD_DC              GPIO_NUM_47
#define RG_GPIO_LCD_BCKL            GPIO_NUM_39
#define RG_GPIO_LCD_RST             GPIO_NUM_3

// SPI SD Card (dedicated SPI2_HOST; 10k pullups on PCB)
#define RG_GPIO_SDSPI_CS            GPIO_NUM_10
#define RG_GPIO_SDSPI_MOSI          GPIO_NUM_11
#define RG_GPIO_SDSPI_CLK           GPIO_NUM_13
#define RG_GPIO_SDSPI_MISO          GPIO_NUM_14

// External I2S DAC (PCM5102A; PAM8406 MUTE#/SHDN# hardwired HIGH to +3.3V_AUDIO)
#define RG_GPIO_SND_I2S_BCK         GPIO_NUM_41
#define RG_GPIO_SND_I2S_WS          GPIO_NUM_42
#define RG_GPIO_SND_I2S_DATA        GPIO_NUM_40
// #define RG_GPIO_SND_AMP_ENABLE   GPIO_NUM_NC

// Default 8-bit proportional arcade pixel font & French language
#define RG_FONT_DEFAULT             RG_FONT_ASTRO_8BIT
#define RG_LANG_DEFAULT             RG_LANG_FR
