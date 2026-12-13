#include "icm20608.h"
#include "board_pins.h"
#include <math.h>

#define RAD_TO_DEG 57.2957795f

/* ICM-20608 Registers */
#define REG_SMPLRT_DIV      0x19U
#define REG_CONFIG          0x1AU
#define REG_GYRO_CONFIG     0x1BU
#define REG_ACCEL_CONFIG    0x1CU
#define REG_ACCEL_CONFIG2   0x1DU
#define REG_ACCEL_XOUT_H    0x3BU
#define REG_PWR_MGMT_1      0x6BU
#define REG_PWR_MGMT_2      0x6CU
#define REG_WHO_AM_I        0x75U

static I2C_HandleTypeDef hi2c3;
static uint16_t imu_dev_addr = ICM20608_ADDR;
static IMU_Data_t imu_data = {0};
static float pitch_offset = 0.0f;
static float roll_offset = 0.0f;
static float raw_pitch = 0.0f;
static float raw_roll = 0.0f;
static bool filter_seeded = false;

static void i2c_bus_recover(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOC_CLK_ENABLE();

    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Pin = IMU_SCL_PIN | IMU_SDA_PIN;
    HAL_GPIO_Init(IMU_I2C_PORT, &gpio);

    HAL_GPIO_WritePin(IMU_I2C_PORT, IMU_SDA_PIN, GPIO_PIN_SET);
    for (int i = 0; i < 9; i++) {
        HAL_GPIO_WritePin(IMU_I2C_PORT, IMU_SCL_PIN, GPIO_PIN_RESET);
        for (volatile int d = 0; d < 200; d++) {}
        HAL_GPIO_WritePin(IMU_I2C_PORT, IMU_SCL_PIN, GPIO_PIN_SET);
        for (volatile int d = 0; d < 200; d++) {}
    }
    /* Generate STOP */
    HAL_GPIO_WritePin(IMU_I2C_PORT, IMU_SDA_PIN, GPIO_PIN_RESET);
    for (volatile int d = 0; d < 200; d++) {}
    HAL_GPIO_WritePin(IMU_I2C_PORT, IMU_SCL_PIN, GPIO_PIN_SET);
    for (volatile int d = 0; d < 200; d++) {}
    HAL_GPIO_WritePin(IMU_I2C_PORT, IMU_SDA_PIN, GPIO_PIN_SET);
}

static bool imu_write_reg(uint8_t reg, uint8_t val)
{
    return HAL_I2C_Mem_Write(&hi2c3, imu_dev_addr, reg, I2C_MEMADD_SIZE_8BIT, &val, 1, 20) == HAL_OK;
}

static bool imu_read_regs(uint8_t reg, uint8_t *buf, uint16_t len)
{
    return HAL_I2C_Mem_Read(&hi2c3, imu_dev_addr, reg, I2C_MEMADD_SIZE_8BIT, buf, len, 20) == HAL_OK;
}

bool ICM_Init(void)
{
    GPIO_InitTypeDef gpio = {0};
    RCC_PeriphCLKInitTypeDef periph_clk = {0};

    i2c_bus_recover();

    periph_clk.PeriphClockSelection = RCC_PERIPHCLK_I2C3;
    periph_clk.I2c3ClockSelection = RCC_I2C3CLKSOURCE_PCLK1;
    HAL_RCCEx_PeriphCLKConfig(&periph_clk);

    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_I2C3_CLK_ENABLE();

    gpio.Pin = IMU_SCL_PIN | IMU_SDA_PIN;
    gpio.Mode = GPIO_MODE_AF_OD;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF4_I2C3;
    HAL_GPIO_Init(IMU_I2C_PORT, &gpio);

    hi2c3.Instance = I2C3;
    hi2c3.Init.Timing = 0x10909CEC; /* 100 kHz @ 80 MHz PCLK1 */
    hi2c3.Init.OwnAddress1 = 0;
    hi2c3.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
    hi2c3.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    hi2c3.Init.OwnAddress2 = 0;
    hi2c3.Init.OwnAddress2Masks = I2C_OA2_NOMASK;
    hi2c3.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    hi2c3.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
    HAL_I2C_Init(&hi2c3);
    HAL_I2CEx_ConfigAnalogFilter(&hi2c3, I2C_ANALOGFILTER_ENABLE);

    uint8_t who = 0;
    imu_dev_addr = ICM20608_ADDR;
    if (!imu_read_regs(REG_WHO_AM_I, &who, 1)) {
        imu_dev_addr = (0x69U << 1);
        if (!imu_read_regs(REG_WHO_AM_I, &who, 1)) {
            imu_data.online = false;
            return false;
        }
    }

    imu_data.who_am_i = who;
    /* ICM-20608-G=0xAF, ICM-20600=0x11, MPU6050=0x68, MPU6500=0x70 */
    if (who == 0x00U || who == 0xFFU) {
        imu_data.online = false;
        return false;
    }

    imu_write_reg(REG_PWR_MGMT_1, 0x80U); /* Device reset */
    HAL_Delay(50);
    imu_write_reg(REG_PWR_MGMT_1, 0x01U); /* Auto-select best clock */
    HAL_Delay(10);
    imu_write_reg(REG_PWR_MGMT_2, 0x00U); /* Enable all 6 axes */
    imu_write_reg(REG_SMPLRT_DIV, 0x09U); /* 100 Hz sample rate */
    imu_write_reg(REG_CONFIG, 0x03U);     /* DLPF ~41 Hz */
    imu_write_reg(REG_GYRO_CONFIG, 0x08U);  /* +-500 dps (65.5 LSB/dps) */
    imu_write_reg(REG_ACCEL_CONFIG, 0x00U); /* +-2g (16384 LSB/g) */
    imu_write_reg(REG_ACCEL_CONFIG2, 0x03U);

    imu_data.online = true;
    filter_seeded = false;
    HAL_Delay(20);
    ICM_Update(0.02f);
    return true;
}

bool ICM_Update(float dt_sec)
{
    if (!imu_data.online) return false;

    uint8_t raw[14];
    if (!imu_read_regs(REG_ACCEL_XOUT_H, raw, 14)) {
        return false;
    }

    int16_t ax_r = (int16_t)((raw[0] << 8) | raw[1]);
    int16_t ay_r = (int16_t)((raw[2] << 8) | raw[3]);
    int16_t az_r = (int16_t)((raw[4] << 8) | raw[5]);
    int16_t t_r  = (int16_t)((raw[6] << 8) | raw[7]);
    int16_t gx_r = (int16_t)((raw[8] << 8) | raw[9]);
    int16_t gy_r = (int16_t)((raw[10] << 8) | raw[11]);
    int16_t gz_r = (int16_t)((raw[12] << 8) | raw[13]);

    imu_data.entropy ^= ((uint32_t)(uint16_t)ax_r << 16) ^ ((uint32_t)(uint16_t)gy_r << 8) ^ (uint32_t)(uint16_t)az_r;

    imu_data.ax_g = (float)ax_r / 16384.0f;
    imu_data.ay_g = (float)ay_r / 16384.0f;
    imu_data.az_g = (float)az_r / 16384.0f;
    imu_data.gx_dps = (float)gx_r / 65.5f;
    imu_data.gy_dps = (float)gy_r / 65.5f;
    imu_data.gz_dps = (float)gz_r / 65.5f;
    imu_data.temp_c = ((float)t_r / 326.8f) + 25.0f;

    /* Pandora PCB places U11 (ICM-20608) rotated 90 deg:
     * +X = board left edge, +Y = board bottom edge, +Z = up.
     * Mapping: roll < 0 = tilt LEFT, roll > 0 = tilt RIGHT;
     *          pitch < 0 = tilt FWD, pitch > 0 = tilt BACK. */
    float acc_roll  = atan2f(imu_data.ax_g, sqrtf(imu_data.ay_g * imu_data.ay_g + imu_data.az_g * imu_data.az_g)) * RAD_TO_DEG;
    float acc_pitch = atan2f(-imu_data.ay_g, sqrtf(imu_data.ax_g * imu_data.ax_g + imu_data.az_g * imu_data.az_g)) * RAD_TO_DEG;

    if (!filter_seeded) {
        raw_roll = acc_roll;
        raw_pitch = acc_pitch;
        filter_seeded = true;
    } else {
        if (dt_sec < 0.001f) dt_sec = 0.001f;
        if (dt_sec > 0.2f) dt_sec = 0.2f;
        raw_roll  = 0.94f * (raw_roll  - imu_data.gy_dps * dt_sec) + 0.06f * acc_roll;
        raw_pitch = 0.94f * (raw_pitch - imu_data.gx_dps * dt_sec) + 0.06f * acc_pitch;
    }

    imu_data.roll_deg  = raw_roll  - roll_offset;
    imu_data.pitch_deg = raw_pitch - pitch_offset;
    return true;
}

void ICM_CalibrateZero(void)
{
    roll_offset = raw_roll;
    pitch_offset = raw_pitch;
    imu_data.roll_deg = 0.0f;
    imu_data.pitch_deg = 0.0f;
}

const IMU_Data_t* ICM_GetData(void)
{
    return &imu_data;
}
