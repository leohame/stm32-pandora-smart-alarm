#ifndef ICM20608_H
#define ICM20608_H

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    bool     online;
    uint8_t  who_am_i;
    float    ax_g;
    float    ay_g;
    float    az_g;
    float    gx_dps;
    float    gy_dps;
    float    gz_dps;
    float    pitch_deg;   /* + = tilt forward/back depending on board orientation */
    float    roll_deg;    /* + = tilt left/right */
    float    temp_c;
    uint32_t entropy;     /* Sensor LSB noise for PRNG seeding */
} IMU_Data_t;

bool ICM_Init(void);
bool ICM_Update(float dt_sec);
void ICM_CalibrateZero(void);
const IMU_Data_t* ICM_GetData(void);

#endif /* ICM20608_H */
