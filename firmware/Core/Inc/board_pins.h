#ifndef BOARD_PINS_H
#define BOARD_PINS_H

#include "stm32l4xx_hal.h"

/* Pandora STM32L475VET6 V2.4 Verified Pinout */

/* Buttons */
#define KEY0_PORT       GPIOD
#define KEY0_PIN        GPIO_PIN_10  /* Active LOW */
#define KEY1_PORT       GPIOD
#define KEY1_PIN        GPIO_PIN_9   /* Active LOW */
#define KEY2_PORT       GPIOD
#define KEY2_PIN        GPIO_PIN_8   /* Active LOW */
#define WKUP_PORT       GPIOC
#define WKUP_PIN        GPIO_PIN_13  /* Active HIGH */

/* RGB LED (Active LOW) */
#define LED_R_PORT      GPIOE
#define LED_R_PIN       GPIO_PIN_7
#define LED_G_PORT      GPIOE
#define LED_G_PIN       GPIO_PIN_8
#define LED_B_PORT      GPIOE
#define LED_B_PIN       GPIO_PIN_9

/* Buzzer (PB2 via NPN S8050 Q4, Active HIGH; also LPTIM1_OUT AF1) */
#define BEEP_PORT       GPIOB
#define BEEP_PIN        GPIO_PIN_2

/* Onboard Motor Driver TC214B (PA0=MOTOR_B, PA1=MOTOR_A -> TIM2_CH1/CH2) */
#define MOTOR_PORT      GPIOA
#define MOTOR_B_PIN     GPIO_PIN_0   /* TIM2_CH1 */
#define MOTOR_A_PIN     GPIO_PIN_1   /* TIM2_CH2 */

/* Optional External Servo PWM on J3 header (PD12 -> TIM4_CH1, 50Hz) */
#define SERVO_PORT      GPIOD
#define SERVO_PIN       GPIO_PIN_12  /* TIM4_CH1 */

/* 1.3" 240x240 TFT LCD (ST7789V, SPI3) */
#define LCD_SPI_PORT    GPIOB
#define LCD_SCK_PIN     GPIO_PIN_3   /* SPI3_SCK AF6 */
#define LCD_MOSI_PIN    GPIO_PIN_5   /* SPI3_MOSI AF6 */
#define LCD_DC_PORT     GPIOB
#define LCD_DC_PIN      GPIO_PIN_4   /* LCD_WR / RS */
#define LCD_RST_PORT    GPIOB
#define LCD_RST_PIN     GPIO_PIN_6
#define LCD_PWR_PORT    GPIOB
#define LCD_PWR_PIN     GPIO_PIN_7   /* Backlight HIGH = ON */
#define LCD_CS_PORT     GPIOD
#define LCD_CS_PIN      GPIO_PIN_7

/* IMU ICM-20608 (I2C3) */
#define IMU_I2C_PORT    GPIOC
#define IMU_SCL_PIN     GPIO_PIN_0   /* I2C3_SCL AF4 */
#define IMU_SDA_PIN     GPIO_PIN_1   /* I2C3_SDA AF4 */
#define ICM20608_ADDR   (0x68U << 1)

#endif /* BOARD_PINS_H */
