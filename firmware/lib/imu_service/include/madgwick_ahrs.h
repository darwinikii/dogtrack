#pragma once

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    float beta;
    float q0, q1, q2, q3;
    float invSampleFreq;
    float roll, pitch, yaw;
    bool anglesComputed;
} madgwick_handle_t;

void madgwick_init(madgwick_handle_t *handle, float sampleFrequency, float beta);
void madgwick_update(madgwick_handle_t *handle, float gx, float gy, float gz, float ax, float ay, float az, float mx, float my, float mz);
void madgwick_update_imu(madgwick_handle_t *handle, float gx, float gy, float gz, float ax, float ay, float az);

float madgwick_get_roll(madgwick_handle_t *handle);
float madgwick_get_pitch(madgwick_handle_t *handle);
float madgwick_get_yaw(madgwick_handle_t *handle);

void madgwick_set_delta_t(madgwick_handle_t *handle, float deltaT);
void madgwick_set_beta(madgwick_handle_t *handle, float beta);
